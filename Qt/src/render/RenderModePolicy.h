#pragma once

#include <QSize>
#include <QRect>
#include <QString>
#include <QtGlobal>

#include <algorithm>
#include "AndroidRenderPolicy.h"
#include <cmath>

namespace RhineRender {

constexpr int MinimumRenderPercent = 50;
constexpr int MaximumRenderPercent = 200;
constexpr int MinimumSupersample = 1;
constexpr int MaximumSupersample = 2;
#ifdef Q_OS_IOS
constexpr bool SupportsRenderUpscaling = false;
constexpr bool SupportsFrameGeneration = false;
#else
constexpr bool SupportsRenderUpscaling = true;
constexpr bool SupportsFrameGeneration = true;
#endif

inline int defaultRenderPercent() {
    return 100;
}

constexpr int MotionRenderPercent = 60;

/** 浏览、唱片转场和集合切换共用一个分辨率档位，停稳时直接解除锁定。 */
class MotionResolution {
  public:
    void beginScroll(qint64 nowMs) {
        m_scrollStartMs = m_lastScrollMs = nowMs;
        m_scrollTravel = 0.;
    }

    // 输入使用实际滑过的曲目或架位数，触摸、滚轮和列表惯性共用同一速度判据。
    void scroll(double travel, qint64 nowMs) {
        if (active() || travel == 0.) {
            return;
        }
        constexpr qint64 windowMs = 160;
        constexpr double minimumTravel = .6;
        constexpr double mediumSpeed = 6. / 1000.; // 每毫秒移动的曲目或架位数
        if (m_lastScrollMs < 0 || nowMs - m_lastScrollMs > windowMs) {
            beginScroll(nowMs);
            return;
        }
        if (nowMs - m_scrollStartMs > windowMs) {
            m_scrollStartMs = m_lastScrollMs;
            m_scrollTravel = 0.;
        }
        m_lastScrollMs = nowMs;
        m_scrollTravel += travel;
        if (std::abs(m_scrollTravel) >=
            std::max(minimumTravel, (nowMs - m_scrollStartMs) * mediumSpeed)) {
            lock(true);
        }
    }

    void beginDiscTransition(bool sampledLow, bool returning) {
        if (returning && !sampledLow) {
            // 放回默认沿用上限，让随后达到阈值的浏览手势接管分辨率。
            *this = {};
        } else {
            lock(sampledLow);
        }
    }

    void beginCollectionTransition(bool phone) {
        lock(phone);
    }

    void beginPlaybackScroll() {
        lock(true);
    }

    void advance(bool scrolling, bool settled) {
        if (m_firstSample) {
            m_firstSample = false;
        } else if (settled && !scrolling && active()) {
            *this = {};
        }
    }

    bool active() const {
        return m_tier != Tier::Idle;
    }

    bool low() const {
        return m_tier == Tier::Low;
    }

  private:
    enum class Tier { Idle, Cap, Low };

    void lock(bool low) {
        m_tier = low ? Tier::Low : Tier::Cap;
        m_firstSample = true;
        beginScroll(-1);
    }

    Tier m_tier = Tier::Idle;
    bool m_firstSample = false;
    qint64 m_scrollStartMs = -1;
    qint64 m_lastScrollMs = -1;
    double m_scrollTravel = 0.;
};

/** 低档以输出尺寸为基准，等比缩小视口并保持纹理原点。 */
inline QRect motionRenderViewport(QSize target, QSize output, bool low, bool yUpInFramebuffer) {
    QSize extent = target;
    if (low && !target.isEmpty() && !output.isEmpty()) {
        constexpr double lowScale = MotionRenderPercent / 100.;
        const double scale = std::min({1., lowScale * output.width() / target.width(),
                                       lowScale * output.height() / target.height()});
        extent = {qMax(1, qRound(target.width() * scale)), qMax(1, qRound(target.height() * scale))};
    }
    const int y = yUpInFramebuffer ? 0 : target.height() - extent.height();
    return {{0, y}, extent};
}

/**
 * 用户请求的 AA/帧生成与最终生效值。
 * 基础渲染倍率与旧版超采样因子的乘积超过 100% 时，超采样独占画质路径。
 * 保留 AA 和帧生成请求，乘积降回 100% 或以下时恢复。
 */
struct RenderMode {
    int renderPercent = 100;
    int supersample = 1;
    QString requestedAaMode = QStringLiteral("off");
    bool requestedFrameGeneration = false;
    bool supersampling = false;
    QString aaMode = QStringLiteral("off");
    bool frameGeneration = false;
};

inline int normalizedRenderPercent(int value, int fallback = defaultRenderPercent()) {
    const int usable = value > 0 ? value : fallback;
    return std::clamp(usable, MinimumRenderPercent, MaximumRenderPercent);
}

inline int normalizedSupersample(int value) {
    return std::clamp(value > 0 ? value : MinimumSupersample, MinimumSupersample, MaximumSupersample);
}

inline bool supersamplingEnabled(int renderPercent, int supersample) {
    const int percent = normalizedRenderPercent(renderPercent);
    const int factor = normalizedSupersample(supersample);
    return factor * percent > 100;
}

/** 设备纹理轴长有限时等比收缩离屏目标，保留请求倍率与窗口尺寸。 */
inline QSize fitRenderTextureSize(QSize requested, int maxTextureDimension) {
    if (maxTextureDimension <= 0 ||
        std::max(requested.width(), requested.height()) <= maxTextureDimension) {
        return requested;
    }
    return requested.scaled(maxTextureDimension, maxTextureDimension, Qt::KeepAspectRatio)
        .expandedTo(QSize(1, 1));
}

/**
 * Android 的 3D 离屏目标在设置页设定值之上再打的折扣。
 *
 * 为什么不是改默认值：用户要的是"设定值 × 0.9 恒定成立"，而不是"默认 67%"。改默认值
 * 只在用户没动过设置时生效，一旦他走过设置页（哪怕只是保存一次 75），折扣就消失了；
 * 乘在消费点上才能对所有取值一致生效，包括 50% / 200% 这些极端档。
 *
 * 为什么只乘 3D：HUD 是独立的 QML item（RHINE_HUD_TEXTURE_SCALE 另有开关），与这条链
 * 无关；用户明确要求 HUD/UI 保持满分辨率，否则文字会糊。
 *
 * 为什么不改 RHINE_RENDER_SCALE 本身：性能面板的"渲染 N%"、CSV 的 render_scale_requested
 * 和设置页的步进档位都以"用户设定值"为口径，把 0.9 塞进环境变量会让面板显示 67% 而他
 * 设的是 75，对不上。
 */
constexpr double AndroidRenderTargetDiscount = 0.9;

/**
 * 竖屏在 0.9 之上再叠的折扣：手机竖屏的可视面积只有横屏的一小片，4096 宽的离屏目标
 * 在里面既不会被看清、又照旧按整幅像素付带宽，所以竖屏只按设定值的 72% 渲染。
 *
 * 判定权在 Flutter：内嵌（RHINE_FLUTTER_HOST_ONLY）时方向真值属于 Dart 的
 * classifyOrientation()，Qt 这边不自己拿窗口宽高猜；Dart 每个快照下发 settings.portrait，
 * EmbeddedSceneHost 把它翻成 RHINE_RENDER_PORTRAIT，这里只读。旋转因此下一帧就换尺寸，
 * 不需要重启，也不需要重建场景。
 */
constexpr double AndroidPortraitRenderTargetDiscount = 0.8;

/** 离屏目标总倍率上限：与 SSAA 倍率、超采样倍数相乘后不允许超过 2×。 */
constexpr double MaximumRenderTargetFactor = 2.;

/**
 * 当前平台是否应用上面的折扣。只用 Q_OS_ANDROID：iOS 走 Metal 另一条 renderSize，
 * 桌面/iOS 的 100% 必须仍是原生像素。RHINE_ANDROID_RENDER_TUNING=0 连带退回 1.0，
 * 与 AndroidRenderPolicy.h 的三条不变式（一键回退）保持一致。
 */
inline bool androidRenderTargetDiscountActive() {
#if defined(Q_OS_ANDROID)
    return androidRenderTuningEnabled();
#else
    return false;
#endif
}

/** 竖屏折扣开关：同样吃 RHINE_ANDROID_RENDER_TUNING=0 的一键回退。 */
inline bool androidPortraitDiscountActive() {
#if defined(Q_OS_ANDROID)
    return androidRenderTuningEnabled() && qEnvironmentVariableIntValue("RHINE_RENDER_PORTRAIT") > 0;
#else
    return false;
#endif
}

/**
 * 平台折扣的乘积。两个折扣是叠加而不是二选一：竖屏是"同一块窗口换了个朝向"，
 * 不是另一种平台，所以横屏 0.9、竖屏 0.9×0.8 = 0.72。
 */
inline double renderTargetDiscount(bool android, bool portrait) {
    double discount = android ? AndroidRenderTargetDiscount : 1.;
    if (android && portrait) {
        discount *= AndroidPortraitRenderTargetDiscount;
    }
    return discount;
}

/** 把"是否 Android、是否竖屏"两个开关合成一个折扣，供调用点一次性取值。 */
inline double currentRenderTargetDiscount() {
    return renderTargetDiscount(androidRenderTargetDiscountActive(), androidPortraitDiscountActive());
}

/**
 * 离屏目标的最终像素倍率（相对窗口）。
 *
 * 先按 2× 封顶再打平台折扣，所以 Android 的实际倍率永远不高于同一设置下的桌面/iOS：
 * 封顶防的是"4K 屏叠加出 16 倍像素"的爆炸场景，折扣是全局降像素杠杆，不该因为先乘
 * 0.9 就把封顶顶到 2× 以上。
 */
inline double renderTargetFactor(const RenderMode &mode, double aaScale, double divisor, bool android,
                                 bool portrait) {
    // renderPercent 由 resolveRenderMode/currentRenderMode 规范化过；这里只兜 0/负值，
    // 不再二次夹到 50..200，免得同一份环境变量在"设置页显示"和"实际像素"上算出两种结果。
    const double scale = std::max(0, mode.renderPercent) / 100.;
    const double aa = std::clamp(aaScale, 1., 2.);
    const double resolve = divisor > 0. ? divisor : 1.;
    const double factor =
        std::min(MaximumRenderTargetFactor, normalizedSupersample(mode.supersample) * scale * aa / resolve);
    return factor * renderTargetDiscount(android, portrait);
}

/** 由上面的倍率换出真实像素尺寸；两个平台的 ScenePostProcess::renderSize 共用这里。 */
inline QSize renderTargetSize(QSize display, const RenderMode &mode, double aaScale, double divisor,
                              bool android, bool portrait) {
    const double factor = renderTargetFactor(mode, aaScale, divisor, android, portrait);
    return {std::max(1, qRound(display.width() * factor)), std::max(1, qRound(display.height() * factor))};
}

inline RenderMode resolveRenderMode(int renderPercent, int supersample, const QString &requestedAaMode,
                                    bool requestedFrameGeneration) {
    RenderMode result;
    result.renderPercent = normalizedRenderPercent(renderPercent);
    result.supersample = normalizedSupersample(supersample);
    result.supersampling = result.supersample * result.renderPercent > 100;
    result.requestedAaMode = requestedAaMode.trimmed().toLower();
    if (result.requestedAaMode.isEmpty()) {
        result.requestedAaMode = QStringLiteral("off");
    }
    result.requestedFrameGeneration = requestedFrameGeneration;
    // iOS 的 MetalFX 时域抗锯齿和超分共用一条路径。
    if (SupportsRenderUpscaling && !result.supersampling) {
        result.aaMode = result.requestedAaMode;
    }
    result.frameGeneration = SupportsFrameGeneration && result.requestedFrameGeneration && !result.supersampling;
    return result;
}

inline RenderMode currentRenderMode(const QString &requestedAaMode, bool requestedFrameGeneration) {
    const int renderPercent = qEnvironmentVariableIntValue("RHINE_RENDER_SCALE");
    return resolveRenderMode(renderPercent,
                             qEnvironmentVariableIntValue("RHINE_SUPERSAMPLE"), requestedAaMode,
                             requestedFrameGeneration);
}

} // namespace RhineRender
