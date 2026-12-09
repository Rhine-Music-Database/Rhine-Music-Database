#include "AndroidGlassRhi.h"

#include "Engine.h"

#include <array>
#include <cstring>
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
        createPipeline();
    }

    void synchronize(QQuickRhiItem *item) override {
        const auto *glass = static_cast<const AndroidGlass *>(item);
        m_dark = glass->dark();
        m_lightX = float(glass->lightX());
        m_lightY = float(glass->lightY());
        parseShapes(glass->shapes());
        setBackgroundTexture(glass->backgroundTexture());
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
        data.res = {float(targetSize.width()), float(targetSize.height()),
                    2.0f, 0.0f};
        data.params0 = {1.55f, 40.0f, 26.0f, 0.04f};
        data.params1 = {0.35f, 1.1f, 0.2f, 48.0f};
        data.light = {m_lightX, m_lightY, 0.30f, 7.0f};
        data.pass = {1.0f, 1.0f, 1.0f, 0.7f};
        for (int i = 0; i < kMaxShapes; ++i) {
            data.shapes[i] = m_shapes[i].shape;
            data.meta[i] = m_shapes[i].meta;
            data.tints[i] = m_shapes[i].tint;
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
        std::array<float, 4> shape{};
        std::array<float, 4> meta{};
        std::array<float, 4> tint{};
    };

    void ensureResources() {
        if (!m_sampler) {
            m_sampler = rhi()->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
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
        blend.srcColor = QRhiGraphicsPipeline::SrcAlpha;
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
        std::fill(m_shapes.begin(), m_shapes.end(), ShapeUniform{});
        for (int i = 0; i < kMaxShapes && i < int(shapes.size()); ++i) {
            const auto map = shapes[i].toMap();
            auto &target = m_shapes[i];
            target.shape = {
                float(map.value("x").toDouble()),
                float(map.value("y").toDouble()),
                float(map.value("w").toDouble() / 2.0),
                float(map.value("h").toDouble() / 2.0),
            };
            target.meta = {
                float(map.value("radius").toDouble()),
                float(map.value("reach").toDouble()),
                map.value("active").toBool() ? 1.0f : 0.0f,
                float(map.value("stretch").toDouble()),
            };
            // meta[2] 是 bevelScale，meta[3] 是 thickScale。上游 sdDrop 用 [0]=radius,
            // [1]=reach, [2]=active, [3]=stretch；material 走 shp(i,1).zw。
            target.meta[2] = float(map.value("bevel").toDouble());
            target.meta[3] = float(map.value("thick").toDouble());
            target.tint = {
                float(map.value("tintR").toDouble()),
                float(map.value("tintG").toDouble()),
                float(map.value("tintB").toDouble()),
                float(map.value("tintA").toDouble()),
            };
        }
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

    QRhiBuffer *m_uniforms = nullptr;
    QRhiShaderResourceBindings *m_bindings = nullptr;
    QRhiGraphicsPipeline *m_pipeline = nullptr;
    QRhiTextureRenderTarget *m_target = nullptr;
    QRhiRenderPassDescriptor *m_renderPass = nullptr;
    QRhiSampler *m_sampler = nullptr;
    QRhiTexture *m_background = nullptr;
    QRhiTexture *m_placeholderTexture = nullptr;
    std::array<ShapeUniform, kMaxShapes> m_shapes{};
    float m_lightX = -0.25f;
    float m_lightY = -0.55f;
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
