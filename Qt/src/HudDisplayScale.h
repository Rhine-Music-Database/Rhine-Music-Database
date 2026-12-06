#pragma once

#include <algorithm>
#include <cmath>

/**
 * One DPI/spacing source for the native HUD in landscape and portrait.
 *
 * Qt window sizes are logical pixels. devicePixelRatio gives physical pixels.
 * logicalDpiX/Y are the platform's DPI after Android's density override.
 *
 * Hud::paint() scales the 1080-high stage to the item height. Its stage width
 * must therefore remain itemWidth / (itemHeight / 1080); changing the stage
 * height or rotating the stage independently makes painted commands, hits and
 * QML input targets disagree.
 */
namespace RhineRender {

struct HudDisplayInput {
    double logicalWidth = 0;
    double logicalHeight = 0;
    double devicePixelRatio = 1;
    double logicalDpi = 0;
    double verticalDpi = 0;
};

struct HudDisplayScale {
    bool portrait = false;
    double physicalWidth = 0;
    double physicalHeight = 0;
    double physicalDpi = 160;
    double dpiScale = 1;
    double compactUnit = 1;
    double stageScale = 0;
    double stageWidth = 1920;
    double stageHeight = 1080;
};

inline HudDisplayScale hudDisplayScale(HudDisplayInput input) {
    constexpr double DesignWidth = 393;
    constexpr double DesignHeight = 1080;
    constexpr double BaselineDpi = 160;
    constexpr double AndroidLogicalBaseDpi = 72;
    constexpr double AndroidReferenceDensity = 2.625;
    constexpr double CompactMinimumDesignHeight = 660;
    const double dpr =
        std::isfinite(input.devicePixelRatio) && input.devicePixelRatio > 0 ? input.devicePixelRatio : 1;
    const bool hasDpi = std::isfinite(input.logicalDpi) && input.logicalDpi > 0;
    const double logicalDpi = hasDpi ? input.logicalDpi : BaselineDpi;
    const double verticalDpi =
        hasDpi && std::isfinite(input.verticalDpi) && input.verticalDpi > 0 ? input.verticalDpi : logicalDpi;
    const double physicalWidth =
        std::isfinite(input.logicalWidth) && input.logicalWidth > 0 ? input.logicalWidth * dpr : 0;
    const double physicalHeight =
        std::isfinite(input.logicalHeight) && input.logicalHeight > 0 ? input.logicalHeight * dpr : 0;
    HudDisplayScale result;
    if (physicalWidth <= 0 || physicalHeight <= 0) {
        return result;
    }
    result.portrait = input.logicalWidth / input.logicalHeight < 1.05;
    result.physicalWidth = physicalWidth;
    result.physicalHeight = physicalHeight;
    // Qt Android's logical DPI is Android density * 72. Platforms that do not
    // provide metrics keep the neutral scale.
    const double androidDensity = std::clamp(logicalDpi / AndroidLogicalBaseDpi, 0.75, 4.);
    result.physicalDpi = std::sqrt(logicalDpi * verticalDpi);
    result.dpiScale = hasDpi ? std::clamp(androidDensity / AndroidReferenceDensity, 0.85, 1.15) : 1.;
    result.stageScale = input.logicalHeight / DesignHeight;
    result.stageWidth = input.logicalWidth / result.stageScale;
    result.stageHeight = DesignHeight;
    const double fullWidthUnit = result.stageWidth / DesignWidth;
    const double safeUnit = DesignHeight / CompactMinimumDesignHeight;
    result.compactUnit = std::min({fullWidthUnit, safeUnit, std::max(0.9, fullWidthUnit * result.dpiScale)});
    return result;
}

} // namespace RhineRender
