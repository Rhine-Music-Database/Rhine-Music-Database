#include "HudDisplayScale.h"
#include <cmath>
#include <cstdio>

namespace {
bool near(double actual, double expected, double tolerance = 1e-9) {
    return std::abs(actual - expected) <= tolerance;
}
} // namespace

int main() {
    const auto phonePortrait = RhineRender::hudDisplayScale(
        {.logicalWidth = 1800 / 2.625, .logicalHeight = 2880 / 2.625, .devicePixelRatio = 2.625,
         .logicalDpi = 378, .verticalDpi = 378});
    // Android override density is not ignored: it is the only source for the
    // touch density used by compact controls.
    if (!phonePortrait.portrait || !near(phonePortrait.dpiScale, 1.2) ||
        !near(phonePortrait.compactUnit, 1.3) ||
        !near(phonePortrait.stageWidth, 1080)) {
        std::fprintf(stderr, "portrait density scale failed: unit=%.9f\n", phonePortrait.compactUnit);
        return 1;
    }
    const auto phoneLandscape = RhineRender::hudDisplayScale(
        {.logicalWidth = 2880 / 2.625, .logicalHeight = 1800 / 2.625, .devicePixelRatio = 2.625,
         .logicalDpi = 378, .verticalDpi = 378});
    if (phoneLandscape.portrait || !near(phoneLandscape.stageScale, phoneLandscape.effectiveHeight / 1080)) {
        std::fprintf(stderr, "landscape stage scale does not use the same density policy\n");
        return 2;
    }
    const auto baselineTablet = RhineRender::hudDisplayScale(
        {.logicalWidth = 1280, .logicalHeight = 800, .devicePixelRatio = 2, .logicalDpi = 315,
         .verticalDpi = 315});
    const auto highDensityTablet = RhineRender::hudDisplayScale(
        {.logicalWidth = 1280, .logicalHeight = 800, .devicePixelRatio = 2, .logicalDpi = 630,
         .verticalDpi = 630});
    if (baselineTablet.portrait ||
        !(highDensityTablet.stageScale > baselineTablet.stageScale)) {
        std::fprintf(stderr, "tablet density normalization failed: baseline=%.9f high=%.9f\n",
                     baselineTablet.stageScale, highDensityTablet.stageScale);
        return 3;
    }
    return 0;
}
