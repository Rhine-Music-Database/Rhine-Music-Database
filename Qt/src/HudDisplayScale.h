#pragma once

#include <algorithm>
#include <cmath>

/**
 * One DPI/spacing source for the native HUD in landscape and portrait.
 *
 * Qt window sizes are logical pixels. devicePixelRatio gives physical pixels.
 * logicalDpiX/Y are the platform's DPI after Android's density override. The
 * design contract is Android's baseline: 393dp grid width and 1080 stage height.
 */
namespace RhineRender {

struct HudDisplayInput {
    double logicalWidth = 0;
    double logicalHeight = 0;
    double devicePixelRatio = 1;
    double logicalDpi = 160;
    double verticalDpi = 160;
};

struct HudDisplayScale {
    bool portrait = false;
    double physicalWidth = 0;
    double physicalHeight = 0;
    double physicalDpi = 160;
    double dpiScale = 1;
    double compactUnit = 1;
    double effectiveHeight = 1080;
    double stageScale = 0;
    double stageWidth = 1920;
    double stageHeight = 1080;
};

inline HudDisplayScale hudDisplayScale(HudDisplayInput input) {
    constexpr double DesignWidth = 393;
    constexpr double DesignHeight = 1080;
    constexpr double BaselineDpi = 160;
    constexpr double AndroidBaselineDensity = 315;
    const double dpr =
        std::isfinite(input.devicePixelRatio) && input.devicePixelRatio > 0 ? input.devicePixelRatio : 1;
    const double horizontalDpi =
        std::isfinite(input.logicalDpi) && input.logicalDpi > 0 ? input.logicalDpi : BaselineDpi;
    const double verticalDpi =
        std::isfinite(input.verticalDpi) && input.verticalDpi > 0 ? input.verticalDpi : horizontalDpi;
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
    // The short edge is the physical screen axis that does not swap on rotation.
    result.physicalDpi = std::sqrt(horizontalDpi * verticalDpi);
    result.dpiScale =
        std::clamp(result.physicalDpi / AndroidBaselineDensity, 0.75, 1.2);
    const double densityWidth = input.logicalWidth;
    result.compactUnit =
        std::clamp(densityWidth / DesignWidth * result.dpiScale, 0.9, 1.3);
    result.effectiveHeight = input.logicalHeight * result.dpiScale;
    if (result.portrait) {
        // Portrait keeps the existing 1080-wide stage and computes its height.
        result.stageWidth = DesignHeight;
        result.stageScale = input.logicalWidth / DesignHeight * result.dpiScale;
        result.stageHeight = input.logicalHeight * result.dpiScale / result.stageScale;
    } else {
        result.stageHeight = DesignHeight;
        result.stageScale = result.effectiveHeight / DesignHeight;
        result.stageWidth = input.logicalWidth * result.dpiScale / result.stageScale;
    }
    return result;
}

} // namespace RhineRender
