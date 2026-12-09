#pragma once

#include <QQuickRhiItem>
#include <QPointer>
#include <QSize>
#include <QVariantList>

#include "Engine.h"

class QQuickWindow;
class QRhiTexture;

/**
 * Android 液态玻璃渲染层。
 *
 * 背景（3D 场景 + 歌词 backdrop + HUD underlay）由 QML 通过 ShaderEffectSource
 * 提供为 sampler2D；玻璃形状（rect/radius/tint）来自 rhine.state.glassShapes。
 * 渲染直接调用 third_party/liquidglass 的物理折射 shader。
 */
class AndroidGlass : public QQuickRhiItem {
    Q_OBJECT
    Q_PROPERTY(Engine *engine READ engine WRITE setEngine NOTIFY engineChanged)
    Q_PROPERTY(QQuickItem *background READ background WRITE setBackground NOTIFY backgroundChanged)
    Q_PROPERTY(QQuickItem *backgroundOverlay READ backgroundOverlay WRITE setBackgroundOverlay
                   NOTIFY backgroundOverlayChanged)
    Q_PROPERTY(qreal backgroundOverlayOpacity READ backgroundOverlayOpacity WRITE setBackgroundOverlayOpacity
                   NOTIFY backgroundOverlayOpacityChanged)
    Q_PROPERTY(QVariantList shapes READ shapes WRITE setShapes NOTIFY shapesChanged)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged)
    Q_PROPERTY(qreal lightX READ lightX WRITE setLightX NOTIFY lightChanged)
    Q_PROPERTY(qreal lightY READ lightY WRITE setLightY NOTIFY lightChanged)

  public:
    explicit AndroidGlass(QQuickItem *parent = nullptr);

    QRhiTexture *backgroundTexture() const;
    QRhiTexture *backgroundOverlayTexture() const;
    Q_INVOKABLE void requestRender() { update(); }

    Engine *engine() const { return m_engine; }
    void setEngine(Engine *engine);
    QQuickItem *background() const { return m_background; }
    void setBackground(QQuickItem *background);
    QQuickItem *backgroundOverlay() const { return m_backgroundOverlay; }
    void setBackgroundOverlay(QQuickItem *background);
    qreal backgroundOverlayOpacity() const { return m_backgroundOverlayOpacity; }
    void setBackgroundOverlayOpacity(qreal opacity);
    QVariantList shapes() const { return m_shapes; }
    void setShapes(const QVariantList &shapes);
    bool dark() const { return m_dark; }
    void setDark(bool dark);
    qreal lightX() const { return m_lightX; }
    void setLightX(qreal value);
    qreal lightY() const { return m_lightY; }
    void setLightY(qreal value);

  signals:
    void engineChanged();
    void backgroundChanged();
    void backgroundOverlayChanged();
    void backgroundOverlayOpacityChanged();
    void shapesChanged();
    void darkChanged();
    void lightChanged();

  protected:
    QQuickRhiItemRenderer *createRenderer() override;

  private:
    Engine *m_engine = nullptr;
    QPointer<QQuickItem> m_background;
    QPointer<QQuickItem> m_backgroundOverlay;
    qreal m_backgroundOverlayOpacity = 0;
    QVariantList m_shapes;
    bool m_dark = false;
    qreal m_lightX = -0.25;
    qreal m_lightY = -0.55;
};

