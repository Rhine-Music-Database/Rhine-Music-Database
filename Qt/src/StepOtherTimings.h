#pragma once

// 与 stepOtherMaxMs 同一步的墙钟分解。整步线程 CPU 仅用于区分计算与等待，不参与求和。
struct StepOtherTimings {
    double prepareMs = 0;
    double archiveMs = 0;
    double glassPrepareMs = 0;
    double glassUpdateMs = 0;
    double glassEffectMs = 0;
    double glassPaintMs = 0;
    double glassBottomBarMs = 0;
    int glassCreated = 0;
    int glassPaints = 0;
    double frameMs = 0;
    double layerMs = 0;
    double spinesMs = 0;
    double coversMs = 0;
    double hudPublishMs = 0;
    double scenePublishMs = 0;
    double stateMs = 0;
    double hitsMs = 0;
    double threadCpuMs = -1;
    double wallMs = 0;
};
