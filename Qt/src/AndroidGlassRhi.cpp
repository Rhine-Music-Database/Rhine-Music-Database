#include "AndroidGlassRhi.h"

#include "Engine.h"

#include <array>
#include <algorithm>
#include <cstring>
#include <utility>
#include <QFile>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGTexture>
#include <QSGTextureProvider>
#include <rhi/qrhi.h>

namespace {

QShader loadShader(const QString &name) {
    QFile file(QStringLiteral(":/shaders/glass/") + name + QStringLiteral(".qsb"));
    if (!file.open(QIODevice::ReadOnly)) {
        qFatal("Missing android glass shader: %s", qPrintable(name));
    }
    const auto shader = QShader::fromSerialized(file.readAll());
    if (!shader.isValid()) {
        qFatal("Invalid android glass shader: %s", qPrintable(name));
    }
    return shader;
}

constexpr int kMaxShapes = 4;

struct GlassUniforms {
    std::array<float, 16> correction;
    std::array<float, 4> res;
    std::array<float, 4> params0;
    std::array<float, 4> params1;
    std::array<float, 4> light;
    std::array<float, 4> pass;
    std::array<float, 4> background;
    std::array<std::array<float, 4>, kMaxShapes> shapes;
    std::array<std::array<float, 4>, kMaxShapes> meta;
    std::array<std::array<float, 4>, kMaxShapes> tints;
};

} // namespace

class AndroidGlassRenderer : public QQuickRhiItemRenderer {
  public:
    ~AndroidGlassRenderer() override {
        if (m_pipeline) {
            m_pipeline->deleteLater();
        }
        if (m_bindings) {
            m_bindings->deleteLater();
        }
        if (m_uniforms) {
            m_uniforms->deleteLater();
        }
        if (m_renderPass) {
            m_renderPass->deleteLater();
        }
        if (m_target) {
            m_target->deleteLater();
        }
    }

    void initialize(QRhiCommandBuffer *commandBuffer) override {
        Q_UNUSED(commandBuffer);
        ensureResources();
        // RhiItem 会在每次 sync 后调用 initialize。backing texture 没变时，
        // target 和 pipeline 可以复用；只有纹理重建（尺寸/格式/混合变化）才重建。
        if (m_target && m_pipeline && m_boundColorTexture == colorTexture() &&
            m_target->pixelSize() == colorTexture()->pixelSize()) {
            return;
        }
        if (m_pipeline) {
            m_pipeline->deleteLater();
            m_pipeline = nullptr;
        }
        if (m_renderPass) {
            m_renderPass->deleteLater();
            m_renderPass = nullptr;
        }
        if (m_target) {
            m_target->deleteLater();
            m_target = nullptr;
        }
        m_target = rhi()->newTextureRenderTarget(
            QRhiTextureRenderTargetDescription{QRhiColorAttachment(colorTexture())});
        m_renderPass = m_target->newCompatibleRenderPassDescriptor();
        m_target->setRenderPassDescriptor(m_renderPass);
        if (!m_target->create()) {
            qFatal("Cannot create android glass render target");
        }
        m_boundColorTexture = colorTexture();
        createPipeline();
    }

    void synchronize(QQuickRhiItem *item) override {
        const auto *glass = static_cast<const AndroidGlass *>(item);
        m_dark = glass->dark();
        m_lightX = float(glass->lightX());
        m_lightY = float(glass->lightY());
        m_backgroundOverlayOpacity = float(glass->backgroundOverlayOpacity());
        parseShapes(glass->shapes());
        setBackgroundTexture(glass->backgroundTexture());
        setBackgroundOverlayTexture(glass->backgroundOverlayTexture());
    }

    void render(QRhiCommandBuffer *commandBuffer) override {
        ensureResources();
        if (!m_target || !m_pipeline) {
            return;
        }

        GlassUniforms data;
        std::memset(&data, 0, sizeof(data));
        const auto targetSize = m_target->pixelSize();
        const auto correction = rhi()->clipSpaceCorrMatrix();
        std::memcpy(data.correction.data(), correction.constData(), sizeof(data.correction));
        // Keep the physical refraction, but use a thin, neutral surface for dock UI.
        // The upstream defaults are designed for standalone thick-glass objects.
        data.params0 = {1.42f, 13.0f, 9.0f, 0.012f};
        data.params1 = {0.45f, 0.8f, 0.2f, 0.5f};
        data.light = {m_lightX, m_lightY, 0.22f, 5.0f};
        data.pass = {1.0f, 0.5f, 0.75f, 0.0f};
        data.background = {m_backgroundOverlay ? m_backgroundOverlayOpacity : 0.0f, 0.0f, 0.0f, 0.0f};
        // glassShapes 使用 1080 高 HUD 舞台坐标。直接映射到目标纹理，
        // 避免遗漏舞台到窗口的缩放（仅使用 item DPR 会让玻璃面偏移/越界）。
        const float scale = float(targetSize.height()) / 1080.0f;
        // Keep the player dock and navigation bar as separate liquid surfaces.
        // u_res.z 是舞台到玻璃像素的比例；坐标已经在 uniforms 中换算，但 shader
        // 的阴影、倒角与折射距离仍按物理像素阈值缩放。
        // ShaderEffectSource 默认 MirrorVertically 已把纹理归一化为 top-down，
        // 与 v_uv 的 top-down 约定一致，所以采样不需要按后端翻转。
        data.res = {float(targetSize.width()), float(targetSize.height()), scale,
                    m_backgroundOverlay ? m_backgroundOverlayOpacity : 0.0f};
        for (int i = 0; i < kMaxShapes; ++i) {
            const auto &raw = m_shapes[i];
            if (raw.active) {
                data.shapes[i] = {raw.x * scale, raw.y * scale,
                                  raw.halfWidth * scale, raw.halfHeight * scale};
                data.meta[i] = {raw.radius * scale, raw.reach * scale,
                                raw.active ? 1.0f : 0.0f, 0.0f};
            } else {
                // 固定 4 槽位数组：未使用的槽位放到远处，避免零尺寸形状
                // 干扰 smin 合成。
                data.shapes[i] = {0.0f, -100000.0f, 1.0f, 1.0f};
                data.meta[i] = {1.0f, 0.0f, 0.0f, 0.0f};
            }
            data.tints[i] = raw.tint;
        }

        auto *updates = rhi()->nextResourceUpdateBatch();
        updates->updateDynamicBuffer(m_uniforms, 0, sizeof(data), &data);
        commandBuffer->resourceUpdate(updates);

        commandBuffer->beginPass(m_target, Qt::transparent, {0.0f, 0});
        commandBuffer->setGraphicsPipeline(m_pipeline);
        commandBuffer->setShaderResources(m_bindings);
        commandBuffer->setViewport({0.0f, 0.0f, float(targetSize.width()), float(targetSize.height())});
        commandBuffer->draw(3);
        commandBuffer->endPass();
    }

  private:
    struct ShapeUniform {
        float x = 0.0f;
        float y = 0.0f;
        float halfWidth = 0.0f;
        float halfHeight = 0.0f;
        float radius = 0.0f;
        float reach = 0.0f;
        bool active = false;
        std::array<float, 4> tint{};
    };

    void ensureResources() {
        if (!m_sampler) {
            m_sampler = rhi()->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::Linear,
                                          QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
            if (!m_sampler->create()) {
                qFatal("Cannot create android glass sampler");
            }
        }
        if (!m_uniforms) {
            m_uniforms =
                rhi()->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(GlassUniforms));
            if (!m_uniforms->create()) {
                qFatal("Cannot create android glass uniform buffer");
            }
        }
        if (!m_bindings) {
            m_bindings = rhi()->newShaderResourceBindings();
            if (!m_placeholderTexture) {
                m_placeholderTexture = rhi()->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1);
                if (!m_placeholderTexture->create()) {
                    qFatal("Cannot create android glass placeholder texture");
                }
            }
            QRhiTexture *texture = m_background ? m_background : m_placeholderTexture;
            m_bindings->setBindings({
                QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage |
                                                             QRhiShaderResourceBinding::FragmentStage,
                                                         m_uniforms),
                QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage,
                                                          texture, m_sampler),
                QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::FragmentStage,
                                                          m_backgroundOverlay ? m_backgroundOverlay
                                                                              : m_placeholderTexture,
                                                          m_sampler),
            });
            if (!m_bindings->create()) {
                qFatal("Cannot create android glass resource bindings");
            }
        }
    }

    void createPipeline() {
        m_pipeline = rhi()->newGraphicsPipeline();
        m_pipeline->setShaderStages(
            {{QRhiShaderStage::Vertex, loadShader(QStringLiteral("androidGlass.vert"))},
             {QRhiShaderStage::Fragment, loadShader(QStringLiteral("androidGlass.frag"))}});
        QRhiGraphicsPipeline::TargetBlend blend;
        blend.enable = true;
        // shader 输出预乘 alpha（glassC * glassM / 阴影为黑色 alpha），
        // 源色系数必须用 One，否则边缘会被二次乘 alpha 而发暗。
        blend.srcColor = QRhiGraphicsPipeline::One;
        blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        blend.srcAlpha = QRhiGraphicsPipeline::One;
        blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        m_pipeline->setTargetBlends({blend});
        m_pipeline->setShaderResourceBindings(m_bindings);
        m_pipeline->setRenderPassDescriptor(m_renderPass);
        m_pipeline->setDepthTest(false);
        m_pipeline->setDepthWrite(false);
        m_pipeline->setSampleCount(1);
        if (!m_pipeline->create()) {
            qFatal("Cannot create android glass pipeline");
        }
    }

    void parseShapes(const QVariantList &shapes) {
        std::array<ShapeUniform, kMaxShapes> parsed{};
        for (int i = 0; i < kMaxShapes && i < int(shapes.size()); ++i) {
            const auto map = shapes[i].toMap();
            auto &target = parsed[i];
            // glassShapesJson 发送左上角 + 全尺寸；shader 的 sdDrop 期望中心 + 半尺寸。
            const double w = map.value("w").toDouble();
            const double h = map.value("h").toDouble();
            target.x = float(map.value("x").toDouble());
            target.y = float(map.value("y").toDouble());
            target.x += float(w / 2.0);
            target.y += float(h / 2.0);
            target.halfWidth = float(w / 2.0);
            target.halfHeight = float(h / 2.0);
            target.radius = float(map.value("radius").toDouble());
            target.reach = float(map.value("reach").toDouble());
            target.active = map.value("active").toBool();
            target.tint = {
                float(map.value("tintR").toDouble()),
                float(map.value("tintG").toDouble()),
                float(map.value("tintB").toDouble()),
                float(map.value("tintA").toDouble()),
            };
        }
        m_shapes = std::move(parsed);
    }

    void setBackgroundTexture(QRhiTexture *texture) {
        if (texture == m_background) {
            return;
        }
        m_background = texture;
        if (m_bindings) {
            m_bindings->deleteLater();
            m_bindings = nullptr;
        }
    }

    void setBackgroundOverlayTexture(QRhiTexture *texture) {
        if (texture == m_backgroundOverlay) {
            return;
        }
        m_backgroundOverlay = texture;
        if (m_bindings) {
            m_bindings->deleteLater();
            m_bindings = nullptr;
        }
    }

    QRhiBuffer *m_uniforms = nullptr;
    QRhiShaderResourceBindings *m_bindings = nullptr;
    QRhiGraphicsPipeline *m_pipeline = nullptr;
    QRhiTextureRenderTarget *m_target = nullptr;
    QRhiRenderPassDescriptor *m_renderPass = nullptr;
    QRhiTexture *m_boundColorTexture = nullptr;
    QRhiSampler *m_sampler = nullptr;
    QRhiTexture *m_background = nullptr;
    QRhiTexture *m_backgroundOverlay = nullptr;
    QRhiTexture *m_placeholderTexture = nullptr;
    std::array<ShapeUniform, kMaxShapes> m_shapes{};
    float m_lightX = -0.25f;
    float m_lightY = -0.55f;
    float m_backgroundOverlayOpacity = 0.0f;
    bool m_dark = false;
};

AndroidGlass::AndroidGlass(QQuickItem *parent) : QQuickRhiItem(parent) {
    setAutoRenderTarget(false);
    setAlphaBlending(true);
    setSampleCount(1);
    setColorBufferFormat(QQuickRhiItem::TextureFormat::RGBA8);
}

QRhiTexture *AndroidGlass::backgroundTexture() const {
    if (!m_background) {
        return nullptr;
    }
    auto *provider = m_background->textureProvider();
    if (!provider) {
        return nullptr;
    }
    auto *texture = provider->texture();
    return texture ? const_cast<QRhiTexture *>(texture->rhiTexture()) : nullptr;
}

QRhiTexture *AndroidGlass::backgroundOverlayTexture() const {
    if (!m_backgroundOverlay) {
        return nullptr;
    }
    auto *provider = m_backgroundOverlay->textureProvider();
    if (!provider) {
        return nullptr;
    }
    auto *texture = provider->texture();
    return texture ? const_cast<QRhiTexture *>(texture->rhiTexture()) : nullptr;
}

void AndroidGlass::setEngine(Engine *engine) {
    if (engine == m_engine) {
        return;
    }
    m_engine = engine;
    emit engineChanged();
    update();
}

void AndroidGlass::setBackground(QQuickItem *background) {
    if (background == m_background) {
        return;
    }
    m_background = background;
    emit backgroundChanged();
    update();
}

void AndroidGlass::setBackgroundOverlay(QQuickItem *background) {
    if (background == m_backgroundOverlay) {
        return;
    }
    m_backgroundOverlay = background;
    emit backgroundOverlayChanged();
    update();
}

void AndroidGlass::setBackgroundOverlayOpacity(qreal opacity) {
    opacity = std::clamp(opacity, qreal(0), qreal(1));
    if (qFuzzyCompare(opacity + 1, m_backgroundOverlayOpacity + 1)) {
        return;
    }
    m_backgroundOverlayOpacity = opacity;
    emit backgroundOverlayOpacityChanged();
    update();
}

void AndroidGlass::setShapes(const QVariantList &shapes) {
    if (shapes == m_shapes) {
        return;
    }
    m_shapes = shapes;
    emit shapesChanged();
    update();
}

void AndroidGlass::setDark(bool value) {
    if (value == m_dark) {
        return;
    }
    m_dark = value;
    emit darkChanged();
    update();
}

void AndroidGlass::setLightX(qreal value) {
    if (value == m_lightX) {
        return;
    }
    m_lightX = value;
    emit lightChanged();
    update();
}

void AndroidGlass::setLightY(qreal value) {
    if (value == m_lightY) {
        return;
    }
    m_lightY = value;
    emit lightChanged();
    update();
}

QQuickRhiItemRenderer *AndroidGlass::createRenderer() {
    return new AndroidGlassRenderer;
}
