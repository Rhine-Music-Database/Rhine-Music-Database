#include "SceneRackVisibility.h"
#include <QtNumeric>

namespace {
// 与 #155 实测一致：aspect=0.2577 时架体压住唱片下缘，0.28 以上不再遮挡。
constexpr double NarrowRackAspect = 0.28;
// 阈值取一帧可见的变化量，避免进入首帧（detail 仍为 0）就把架体抽走。
constexpr double DetailVisibleAt = 0.02;
}

bool songPageRackHidden(bool portrait, bool viewer, double aspect, double detail, bool cameraSettled,
                        bool previouslyHidden) {
    // 资料库（mode=archive）与回位完成的帧：detail 已回落，架体必须画出来。
    if (!portrait || viewer || detail <= DetailVisibleAt) {
        return false;
    }
    // 舞台高度归一化后再求宽高比，恰好 0.28 的窗口可能向下舍入。
    if (aspect < NarrowRackAspect && !qFuzzyCompare(aspect, NarrowRackAspect)) {
        return true;
    }
    // 曾经因窄屏隐藏、随后视口变宽：先等镜头适配新视口，避免插值中的镜头上缘压到盘心。
    return previouslyHidden && !cameraSettled;
}
