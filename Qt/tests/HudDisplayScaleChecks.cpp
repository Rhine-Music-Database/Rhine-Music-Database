#include "HudDisplayScale.h"
#include <cmath>
#include <cstdio>

namespace {
bool near(double actual, double expected, double tolerance = 1e-9) {
    return std::abs(actual - expected) <= tolerance;
}
} // namespace

int main() {
    const auto phonePortrait = RhineRender::hudDisplayScale({.logicalWidth = 762,
                                                             .logicalHeight = 1219,
                                                             .devicePixelRatio = 2.3625,
                                                             .logicalDpi = 170.1,
                                                             .verticalDpi = 170.1});
    // Android override density still changes compact spacing, but must not
    // rotate the stage or break Hud::paint()'s coordinate invariant.
    if (!phonePortrait.portrait || !near(phonePortrait.dpiScale, .9, 1e-6) ||
        !near(phonePortrait.compactUnit, phonePortrait.stageWidth / 393. * .9, 1e-6) ||
        !near(phonePortrait.stageWidth, 762. / (1219. / 1080.)) || !near(phonePortrait.stageHeight, 1080)) {
        std::fprintf(stderr, "portrait density scale failed: unit=%.9f width=%.9f\n",
                     phonePortrait.compactUnit, phonePortrait.stageWidth);
        return 1;
    }
    const auto phonePortrait420 = RhineRender::hudDisplayScale({.logicalWidth = 1800. / 2.625,
                                                                .logicalHeight = 2880. / 2.625,
                                                                .devicePixelRatio = 2.625,
                                                                .logicalDpi = 189,
                                                                .verticalDpi = 189});
    if (!phonePortrait420.portrait || !near(phonePortrait420.dpiScale, 1.) ||
        !(phonePortrait420.compactUnit > phonePortrait.compactUnit) ||
        phonePortrait420.compactUnit > 1080. / 660. + 1e-9) {
        std::fprintf(stderr, "display-density change did not resize compact content\n");
        return 2;
    }
    const auto phoneLandscape = RhineRender::hudDisplayScale({.logicalWidth = 1219,
                                                              .logicalHeight = 762,
                                                              .devicePixelRatio = 2.3625,
                                                              .logicalDpi = 170.1,
                                                              .verticalDpi = 170.1});
    if (phoneLandscape.portrait || !near(phoneLandscape.stageScale, 762. / 1080.) ||
        !near(phoneLandscape.stageWidth, 1219. / (762. / 1080.)) || !near(phoneLandscape.stageHeight, 1080)) {
        std::fprintf(stderr, "landscape stage scale broke the HUD coordinate invariant\n");
        return 3;
    }
    const auto baselineTablet = RhineRender::hudDisplayScale({.logicalWidth = 1280,
                                                              .logicalHeight = 800,
                                                              .devicePixelRatio = 2,
                                                              .logicalDpi = 170.1,
                                                              .verticalDpi = 170.1});
    const auto highDensityTablet = RhineRender::hudDisplayScale({.logicalWidth = 1280,
                                                                 .logicalHeight = 800,
                                                                 .devicePixelRatio = 3,
                                                                 .logicalDpi = 216,
                                                                 .verticalDpi = 216});
    if (baselineTablet.portrait || !near(baselineTablet.stageWidth, highDensityTablet.stageWidth) ||
        !near(baselineTablet.stageHeight, highDensityTablet.stageHeight) ||
        !(highDensityTablet.dpiScale > baselineTablet.dpiScale)) {
        std::fprintf(stderr, "tablet density normalization failed: baseline=%.9f high=%.9f\n",
                     baselineTablet.dpiScale, highDensityTablet.dpiScale);
        return 4;
    }
    return 0;
}
