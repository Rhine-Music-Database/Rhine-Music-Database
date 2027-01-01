#include "Engine.h"
#include "MusicData.h"
#include "NativeScene.h"
#include "RhiScene.h"
#include "WindowsRoundedCorners.h"
#include "WindowsWindowSize.h"
#include "render/RenderModePolicy.h"

#include <QDebug>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QRect>
#include <QSize>
#include <QString>

namespace {

constexpr int SupersamplePercent = 200;

void setRenderEnvironment(int renderPercent, int supersample = 1) {
    qputenv("RHINE_RENDER_SCALE", QByteArray::number(renderPercent));
    qputenv("RHINE_SUPERSAMPLE", QByteArray::number(supersample));
}

QJsonArray trackColumns() {
    const QJsonArray songs{QJsonObject{{"kind", "song"}, {"key", "song:track"}, {"title", "Track"}}};
    QJsonArray columns;
    for (int position = 0; position < 16; ++position) {
        columns.append(QJsonObject{{"position", position}, {"key", QString::number(position)}, {"songs", songs}});
    }
    return columns;
}

// 与 DiscLabelCacheChecks 的 archive 相机片段相同：先停稳，再启动 overview 手势推进一拍。
void prepareArchive(NativeScene &scene, int renderPercent = SupersamplePercent, bool dynamicResolution = true) {
    scene.resize(1920, 1080);
    scene.setDynamicResolution(dynamicResolution);
    scene.setMode("archive");
    scene.setArchiveColumns(trackColumns(), 7, 0);
    scene.sample(1.0);
}

QJsonObject gestureMotionFrame(NativeScene &scene) {
    scene.setArchiveGesture(true);
    scene.sample(1.0);
    const auto moving = scene.sample(1.006);
    scene.setArchiveGesture(false);
    return moving;
}

QJsonObject settle(NativeScene &scene, double start, int frames = 360) {
    QJsonObject last;
    for (int frame = 1; frame <= frames; ++frame) {
        last = scene.sample(start + frame / 60.0);
    }
    return last;
}

// 契约 §6 第 1 条：200% 超采样、动态解析度开启，相机或唱片运动时发出 motionRenderCap，停稳不带。
bool checkArchiveCameraAndDiscMotionCaps(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL archiveCameraCap setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        if (!moving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL archiveCameraCap: 200% + dynamic on, archive camera moving: frame lacks motionRenderCap=true"
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS archiveCameraCap: archive camera motion carries motionRenderCap=true at 200%";
        }
        const auto idle = settle(scene, 1.006);
        if (idle.contains("motionRenderCap")) {
            qCritical().noquote() << "FAIL archiveCameraCap: settled archive frame still carries motionRenderCap";
            ok = false;
        } else {
            qInfo().noquote() << "PASS archiveCameraCap: settled archive frame carries no motionRenderCap";
        }
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL discTransitionCap setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setMode("detail");
        const auto discMoving = scene.sample(1.016);
        if (!discMoving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL discTransitionCap: 200% + dynamic on, disc transition moving: frame lacks motionRenderCap=true"
                                  << "mode=" << discMoving.value("mode").toString()
                                  << "motionRenderLow=" << discMoving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS discTransitionCap: disc transition motion carries motionRenderCap=true at 200%";
        }
        if (discMoving.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL discTransitionCap: disc transition (cap tier) unexpectedly carried motionRenderLow";
            ok = false;
        }
    }
    return ok;
}

// 契约 §6 第 2 条：动态解析度关闭时不带 motionRenderCap。
bool checkDynamicResolutionOffSuppressesCap(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL dynamicResolutionOff setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene, SupersamplePercent, false);
        const auto moving = gestureMotionFrame(scene);
        if (moving.contains("motionRenderCap") || moving.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL dynamicResolutionOff: dynamic resolution off, moving frame carried motion render flags"
                                  << "motionRenderCap=" << moving.value("motionRenderCap").toBool()
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS dynamicResolutionOff: dynamic resolution off, moving frame carries no motionRenderCap";
        }
    }
    {
        // 正向对照：同一组环境下把动态解析度打开，基线也必须在此失败（缺 motionRenderCap）。
        NativeScene scene(root);
        if (!scene.ready()) {
            return false;
        }
        prepareArchive(scene, SupersamplePercent, true);
        const auto moving = gestureMotionFrame(scene);
        if (!moving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL dynamicResolutionOff control: dynamic resolution on, moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS dynamicResolutionOff control: dynamic resolution on, moving frame carries motionRenderCap=true";
        }
    }
    return ok;
}

// 契约 §6 第 3 条：100% 输出时不带 motionRenderCap。
bool checkOneHundredPercentOutputSuppressesCap(const QString &root) {
    bool ok = true;
    {
        setRenderEnvironment(100);
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL fullHdOutput setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        if (moving.contains("motionRenderCap") || moving.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL fullHdOutput: 100% output, moving frame carried motion render flags"
                                  << "motionRenderCap=" << moving.value("motionRenderCap").toBool()
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS fullHdOutput: 100% output, moving frame carries no motionRenderCap";
        }
    }
    {
        setRenderEnvironment(SupersamplePercent);
        NativeScene scene(root);
        if (!scene.ready()) {
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        if (!moving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL fullHdOutput control: 200% output, moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS fullHdOutput control: 200% output, moving frame carries motionRenderCap=true";
        }
    }
    return ok;
}

// 契约 §6 第 4 条：低档（60%）生效时只带 motionRenderLow，不带 motionRenderCap。
bool checkLowTierFastScrollSuppressesCap(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        // 正向对照：非低档运动必须有 motionRenderCap。
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL lowTierScroll setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        if (!moving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL lowTierScroll control: 200% cap-tier motion lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS lowTierScroll control: 200% cap-tier motion carries motionRenderCap=true";
        }
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveScrolling(true);
        scene.beginArchiveScroll(11050);
        scene.recordArchiveScroll(.8, 11070);
        QJsonObject moving;
        for (int i = 1; i <= 12; ++i) {
            scene.setArchiveGesture(false, 0., i % 2 == 0 ? -0.8 : 0.8);
            moving = scene.sample(11.05 + i / 120.0);
        }
        if (!moving.value("motionRenderLow").toBool()) {
            qCritical().noquote() << "FAIL lowTierScroll setup: fast archive scroll did not lock motionRenderLow=true";
            ok = false;
        } else if (moving.contains("motionRenderCap")) {
            qCritical().noquote() << "FAIL lowTierScroll: low-tier (60%) frame carried motionRenderCap"
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool()
                                  << "motionRenderCap=" << moving.value("motionRenderCap").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS lowTierScroll: low-tier frame carries motionRenderLow=true and no motionRenderCap";
        }
        scene.setArchiveGesture(false);
        scene.setArchiveScrolling(false);
        const auto idle = settle(scene, 11.15, 360);
        if (idle.contains("motionRenderLow") || idle.contains("motionRenderCap")) {
            qCritical().noquote() << "FAIL lowTierScroll: rest frame after low-tier motion carried render flags"
                                  << "motionRenderLow=" << idle.value("motionRenderLow").toBool()
                                  << "motionRenderCap=" << idle.value("motionRenderCap").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS lowTierScroll: rest frame after low-tier motion carries no motion flags";
        }
    }
    return ok;
}

// 契约 §6 第 5 条：viewer 开启时不带 motionRenderCap。
bool checkViewerOpenSuppressesCap(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    NativeScene scene(root);
    if (!scene.ready()) {
        qCritical().noquote() << "FAIL viewerOpenCap setup: NativeScene not ready:" << scene.failure;
        return false;
    }
    prepareArchive(scene);
    const auto moving = gestureMotionFrame(scene);
    if (!moving.value("motionRenderCap").toBool()) {
        qCritical().noquote() << "FAIL viewerOpenCap control: moving frame before opening viewer lacks motionRenderCap=true";
        ok = false;
    } else {
        qInfo().noquote() << "PASS viewerOpenCap control: moving frame before opening viewer carries motionRenderCap=true";
    }
    scene.openViewer();
    if (!scene.viewerOpen()) {
        qCritical().noquote() << "FAIL viewerOpenCap setup: openViewer() did not open the viewer";
        return false;
    }
    QJsonObject opened = scene.sample(1.022);
    for (int frame = 1; frame <= 30; ++frame) {
        opened = scene.sample(1.022 + frame / 60.0);
    }
    if (opened.isEmpty() || opened.contains("motionRenderCap") || opened.contains("motionRenderLow")) {
        qCritical().noquote() << "FAIL viewerOpenCap: viewer-open frame carried motion render flags"
                              << "empty=" << opened.isEmpty()
                              << "viewerOpen=" << scene.viewerOpen()
                              << "motionRenderCap=" << opened.value("motionRenderCap").toBool()
                              << "motionRenderLow=" << opened.value("motionRenderLow").toBool();
        ok = false;
    } else {
        qInfo().noquote() << "PASS viewerOpenCap: viewer-open frame carries no motionRenderCap";
    }
    return ok;
}

// 契约 §6 第 6 条：200% 封顶视口坐标回归（纯函数钩子，断言完整 QRect，不仅尺寸）。
bool checkViewportCoordinateRegressionAt200Percent() {
    bool ok = true;
#ifdef RHINE_RENDER_MOTION_EXTENT_HOOK
    const QSize output(2561, 1529);
    const QSize target(5122, 3058); // 200% 超采样目标尺寸
    const QSize expectedLow(qRound(output.width() * 0.6), qRound(output.height() * 0.6));
    const QSize cappedExtent = RhineRender::motionRenderExtent(target, output, false, true);
    const QSize uncappedExtent = RhineRender::motionRenderExtent(target, output, false, false);
    const QSize lowExtent = RhineRender::motionRenderExtent(target, output, true, true);
    if (cappedExtent.width() > output.width() || cappedExtent.height() > output.height()) {
        qCritical().noquote() << "FAIL viewportCoord: cap=true extent exceeds 100% output pixels"
                              << "extent=" << cappedExtent << "output=" << output;
        ok = false;
    } else {
        qInfo().noquote() << "PASS viewportCoord: cap=true extent fits 100% output pixels" << cappedExtent;
    }
    if (uncappedExtent != target) {
        qCritical().noquote() << "FAIL viewportCoord: cap=false extent is not the 200% target"
                              << "extent=" << uncappedExtent << "target=" << target;
        ok = false;
    } else {
        qInfo().noquote() << "PASS viewportCoord: cap=false extent equals 200% target" << uncappedExtent;
    }
    if (lowExtent != target) {
        qCritical().noquote() << "FAIL viewportCoord: low=true extent is not the 200% target"
                              << "extent=" << lowExtent << "target=" << target;
        ok = false;
    } else {
        qInfo().noquote() << "PASS viewportCoord: low=true extent equals 200% target" << lowExtent;
    }
    // 修复前/修复后共用同一份冻结测试源：修复版提供带 cap 参数的 5 参重载；
    // 基线树没有该符号，走旧的两段组合（extent -> viewport），运行期真实暴露 Y 偏移缺陷。
#ifdef RHINE_RENDER_MOTION_VIEWPORT_CAP_HOOK
    const QRect cappedDown = RhineRender::motionRenderViewport(target, output, false, true, false);
    const QRect cappedUp = RhineRender::motionRenderViewport(target, output, false, true, true);
#else
    const QRect cappedDown = RhineRender::motionRenderViewport(cappedExtent, output, false, false);
    const QRect cappedUp = RhineRender::motionRenderViewport(cappedExtent, output, false, true);
#endif
    const QRect uncappedDown = RhineRender::motionRenderViewport(uncappedExtent, output, false, false);
    const QRect lowDown = RhineRender::motionRenderViewport(lowExtent, output, true, false);
    const QRect lowUp = RhineRender::motionRenderViewport(lowExtent, output, true, true);
    const auto expectRect = [&ok](const char *label, const QRect &actual, const QRect &expected) {
        if (actual != expected) {
            qCritical().noquote() << "FAIL viewportCoord:" << label << "actual=" << actual
                                  << "expected=" << expected;
            ok = false;
        } else {
            qInfo().noquote() << "PASS viewportCoord:" << label << actual;
        }
    };
    expectRect("cap=true low=false yUp=false", cappedDown, QRect(0, 1529, 2561, 1529));
    expectRect("cap=true low=false yUp=true", cappedUp, QRect(0, 0, 2561, 1529));
    expectRect("cap=false low=false yUp=false", uncappedDown, QRect(0, 0, 5122, 3058));
    expectRect("low=true yUp=false", lowDown,
               QRect(0, 3058 - expectedLow.height(), expectedLow.width(), expectedLow.height()));
    expectRect("low=true yUp=true", lowUp, QRect(0, 0, expectedLow.width(), expectedLow.height()));
#else
    qCritical().noquote() << "FAIL viewportCoord: RenderModePolicy.h lacks RHINE_RENDER_MOTION_EXTENT_HOOK / RhineRender::motionRenderExtent; RhiScene viewport cap has no runnable seam";
    ok = false;
#endif
    return ok;
}

// 契约 §6 第 7 条：Engine 签名把 motionRenderCap 翻转视为不稳定，geometryRevision 必须变化。
bool checkBootGeometryRevisionTracksCapFlip(const QString &root) {
    // 100% 时 boot 模式不带 motionRenderCap；200% 时 boot 条件使它带上，翻转期间其余签名字段静止。
    setRenderEnvironment(100);
    Engine engine(root, true);
    if (!engine.ready()) {
        qCritical().noquote() << "FAIL bootRevision setup: Engine not ready:" << engine.scene.failure;
        return false;
    }
    engine.scene.setDynamicResolution(true);
    engine.scene.setMode("boot");
    const double time = 5.0;
    quint64 revision = engine.geometryRevision();
    int stableSteps = 0;
    for (int attempt = 0; attempt < 240 && stableSteps < 3; ++attempt) {
        engine.scene.setMode("boot");
        engine.step(time);
        const quint64 next = engine.geometryRevision();
        if (next == revision) {
            ++stableSteps;
        } else {
            stableSteps = 0;
            revision = next;
        }
    }
    if (stableSteps < 3) {
        qCritical().noquote() << "FAIL bootRevision setup: boot frame never stabilized; geometryRevision=" << revision;
        return false;
    }
    bool ok = true;
    setRenderEnvironment(SupersamplePercent);
    const quint64 beforeUp = engine.geometryRevision();
    engine.scene.setMode("boot");
    engine.step(time);
    const quint64 afterUp = engine.geometryRevision();
    const bool capUp = engine.frame().value("motionRenderCap").toBool();
    if (!capUp) {
        qCritical().noquote() << "FAIL bootRevision: 200% boot frame lacks motionRenderCap=true (cap did not flip on)";
        ok = false;
    }
    if (afterUp <= beforeUp) {
        qCritical().noquote() << "FAIL bootRevision: motionRenderCap false->true did not change geometryRevision"
                              << "before=" << beforeUp << "after=" << afterUp << "cap=" << capUp;
        ok = false;
    } else {
        qInfo().noquote() << "PASS bootRevision: motionRenderCap false->true bumped geometryRevision"
                          << beforeUp << "->" << afterUp;
    }
    setRenderEnvironment(100);
    engine.scene.setMode("boot");
    engine.step(time);
    const quint64 afterDown = engine.geometryRevision();
    const bool capDown = engine.frame().value("motionRenderCap").toBool();
    if (capDown) {
        qCritical().noquote() << "FAIL bootRevision: 100% boot frame unexpectedly carries motionRenderCap=true";
        ok = false;
    }
    if (afterDown <= afterUp) {
        qCritical().noquote() << "FAIL bootRevision: motionRenderCap true->false did not change geometryRevision"
                              << "before=" << afterUp << "after=" << afterDown << "cap=" << capDown;
        ok = false;
    } else {
        qInfo().noquote() << "PASS bootRevision: motionRenderCap true->false bumped geometryRevision"
                          << afterUp << "->" << afterDown;
    }
    return ok;
}

// ===== 契约 §6 第 8 条（F-004 审查补充）=====

bool frameHasCap(const QJsonObject &frame) {
    return frame.value("motionRenderCap").toBool();
}

bool frameHasLow(const QJsonObject &frame) {
    return frame.value("motionRenderLow").toBool();
}

// 8a：motionRenderCapGate 全组合（64 种）＋ motionRenderViewport yUp=true 路径。
bool checkMotionRenderCapGateMatrixAndLowViewport() {
    bool ok = true;
#ifdef RHINE_RENDER_MOTION_CAP_GATE_HOOK
    int mismatches = 0;
    for (int bits = 0; bits < 64; ++bits) {
        const bool dynamicResolution = (bits & 1) != 0;
        const bool freeze = (bits & 2) != 0;
        const bool captureOnly = (bits & 4) != 0;
        const bool viewerOpen = (bits & 8) != 0;
        const bool boot = (bits & 16) != 0;
        const bool motionCap = (bits & 32) != 0;
        const bool expected = dynamicResolution && !freeze && !captureOnly && !viewerOpen && (boot || motionCap);
        const bool actual = RhineRender::motionRenderCapGate(dynamicResolution, freeze, captureOnly,
                                                             viewerOpen, boot, motionCap);
        if (actual != expected) {
            ++mismatches;
            if (mismatches <= 6) {
                qCritical().noquote() << "FAIL capGate: combination mismatch"
                                      << "dynamic=" << dynamicResolution << "freeze=" << freeze
                                      << "captureOnly=" << captureOnly << "viewerOpen=" << viewerOpen
                                      << "boot=" << boot << "motionCap=" << motionCap
                                      << "expected=" << expected << "actual=" << actual;
            }
        }
    }
    if (mismatches != 0) {
        qCritical().noquote() << "FAIL capGate: motionRenderCapGate mismatched" << mismatches << "of 64 combinations";
        ok = false;
    } else {
        qInfo().noquote() << "PASS capGate: motionRenderCapGate matched all 64 combinations";
    }
#else
    qCritical().noquote() << "FAIL capGate: RenderModePolicy.h lacks RHINE_RENDER_MOTION_CAP_GATE_HOOK / RhineRender::motionRenderCapGate";
    ok = false;
#endif
    const QSize output(2561, 1529);
    const QSize target(5122, 3058);
    const QSize expectedLow(qRound(output.width() * 0.6), qRound(output.height() * 0.6));
    const QRect up = RhineRender::motionRenderViewport(target, output, true, true);
    const QRect down = RhineRender::motionRenderViewport(target, output, true, false);
    const QRect expectedUp(QPoint(0, 0), expectedLow);
    const QRect expectedDown(QPoint(0, target.height() - expectedLow.height()), expectedLow);
    if (up != expectedUp || down != expectedDown) {
        qCritical().noquote() << "FAIL lowViewport: low viewport wrong"
                              << "up=" << up << "expectedUp=" << expectedUp
                              << "down=" << down << "expectedDown=" << expectedDown;
        ok = false;
    } else {
        qInfo().noquote() << "PASS lowViewport: yUp=true low viewport" << up
                          << "and yUp=false" << down;
    }
    return ok;
}

// 8b：freeze（review freeze）与 captureOnly 抑制 motionRenderCap，解除后恢复。
bool checkReviewFreezeAndCaptureOnlySuppressCap(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL reviewFreeze setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        if (!scene.review("boot")) {
            qCritical().noquote() << "FAIL reviewFreeze setup: review(\"boot\") failed:" << scene.failure;
            ok = false;
        } else {
            const auto frozen = scene.sample(2.2);
            if (!frozen.value("reference").toBool()) {
                qCritical().noquote() << "FAIL reviewFreeze setup: review frame did not set reference=true";
                ok = false;
            }
            if (frozen.contains("motionRenderCap") || frozen.contains("motionRenderLow")) {
                qCritical().noquote() << "FAIL reviewFreeze: frozen boot frame carried render flags"
                                      << "motionRenderCap=" << frameHasCap(frozen)
                                      << "motionRenderLow=" << frameHasLow(frozen);
                ok = false;
            } else {
                qInfo().noquote() << "PASS reviewFreeze: frozen boot frame carries no motionRenderCap";
            }
            scene.setMode("boot");
            const auto control = scene.sample(2.2);
            if (!frameHasCap(control)) {
                qCritical().noquote() << "FAIL reviewFreeze control: boot frame after unfreeze lacks motionRenderCap=true";
                ok = false;
            } else {
                qInfo().noquote() << "PASS reviewFreeze control: boot frame after unfreeze carries motionRenderCap=true";
            }
        }
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL captureOnly setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL captureOnly control: moving archive frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS captureOnly control: moving archive frame carries motionRenderCap=true";
        }
        scene.captureOnly(true);
        const auto captured = scene.sample(1.012);
        if (captured.contains("motionRenderCap") || captured.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL captureOnly: captured frame carried render flags"
                                  << "motionRenderCap=" << frameHasCap(captured)
                                  << "motionRenderLow=" << frameHasLow(captured);
            ok = false;
        } else {
            qInfo().noquote() << "PASS captureOnly: captured frame carries no motionRenderCap";
        }
        scene.captureOnly(false);
        const auto resumed = scene.sample(1.018);
        if (!frameHasCap(resumed)) {
            qCritical().noquote() << "FAIL captureOnly release: moving frame after captureOnly(false) lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS captureOnly release: cap restored after captureOnly(false)";
        }
        scene.setArchiveGesture(false);
        settle(scene, 1.018, 360);
    }
    return ok;
}

// 8c：运动中切 dynamic-resolution（off/on）＋ dynamic off 与 fast scroll（low 触发路径）组合。
bool checkDynamicResolutionSwitchAndOffLowScroll(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL dynamicSwitch setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL dynamicSwitch control: moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS dynamicSwitch control: moving frame carries motionRenderCap=true";
        }
        scene.setDynamicResolution(false);
        const auto off = scene.sample(1.012);
        if (off.contains("motionRenderCap") || off.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL dynamicSwitch: dynamic off during motion carried render flags"
                                  << "motionRenderCap=" << frameHasCap(off)
                                  << "motionRenderLow=" << frameHasLow(off);
            ok = false;
        } else {
            qInfo().noquote() << "PASS dynamicSwitch: dynamic off during motion clears motionRenderCap";
        }
        scene.setDynamicResolution(true);
        const auto on = scene.sample(1.018);
        if (!frameHasCap(on)) {
            qCritical().noquote() << "FAIL dynamicSwitch: dynamic on during motion did not restore motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS dynamicSwitch: dynamic on during motion restores motionRenderCap=true";
        }
        scene.setArchiveGesture(false);
        settle(scene, 1.018, 360);
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL dynamicOffLowScroll setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene, SupersamplePercent, false);
        scene.setArchiveScrolling(true);
        scene.beginArchiveScroll(11050);
        scene.recordArchiveScroll(.8, 11070);
        QJsonObject moving;
        for (int i = 1; i <= 12; ++i) {
            scene.setArchiveGesture(false, 0., i % 2 == 0 ? -0.8 : 0.8);
            moving = scene.sample(11.05 + i / 120.0);
        }
        if (moving.contains("motionRenderCap") || moving.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL dynamicOffLowScroll: fast scroll with dynamic off carried render flags"
                                  << "motionRenderCap=" << frameHasCap(moving)
                                  << "motionRenderLow=" << frameHasLow(moving);
            ok = false;
        } else {
            qInfo().noquote() << "PASS dynamicOffLowScroll: fast scroll carries neither motionRenderLow nor motionRenderCap";
        }
        scene.setArchiveGesture(false);
        scene.setArchiveScrolling(false);
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            return false;
        }
        prepareArchive(scene);
        const auto control = gestureMotionFrame(scene);
        if (!frameHasCap(control)) {
            qCritical().noquote() << "FAIL dynamicOffLowScroll control: dynamic on moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS dynamicOffLowScroll control: dynamic on moving frame carries motionRenderCap=true";
        }
    }
    return ok;
}

// 8d：125% 与 supersample>1 超采样，以及 100%×1 对照。
bool checkSupersampleVariantCaps(const QString &root) {
    bool ok = true;
    struct Variant {
        int percent;
        int factor;
        bool expectCap;
        const char *label;
    };
    const Variant variants[] = {
        {125, 1, true, "125% x supersample1"},
        {100, 2, true, "100% x supersample2"},
        {100, 1, false, "100% x supersample1 control"},
    };
    for (const auto &variant : variants) {
        setRenderEnvironment(variant.percent, variant.factor);
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL supersampleVariant setup (" << variant.label << "): NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        const bool cap = frameHasCap(moving);
        if (cap != variant.expectCap) {
            qCritical().noquote() << "FAIL supersampleVariant" << variant.label
                                  << "expected motionRenderCap=" << variant.expectCap << "actual=" << cap;
            ok = false;
        } else {
            qInfo().noquote() << "PASS supersampleVariant" << variant.label
                              << (cap ? "carries motionRenderCap=true" : "carries no motionRenderCap");
        }
    }
    return ok;
}

// 8e：boot→archive／detail 切换后停稳，不残留 motionRenderCap／motionRenderLow。
bool checkBootTransitionClearsMotionFlags(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    for (const QString &target : {QString("archive"), QString("detail")}) {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL bootTransition->" << target << "setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        scene.resize(1920, 1080);
        scene.setDynamicResolution(true);
        scene.setMode("boot");
        const auto bootFrame = scene.sample(5.0);
        if (!frameHasCap(bootFrame)) {
            qCritical().noquote() << "FAIL bootTransition->" << target << "control: boot frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS bootTransition->" << target << "control: boot frame carries motionRenderCap=true";
        }
        scene.setMode(target);
        if (target == "archive") {
            scene.setArchiveColumns(trackColumns(), 7, 0);
        }
        scene.sample(5.1);
        const auto idle = settle(scene, 5.1, 360);
        if (idle.contains("motionRenderCap") || idle.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL bootTransition->" << target
                                  << "settled frame carried residual render flags"
                                  << "motionRenderCap=" << frameHasCap(idle)
                                  << "motionRenderLow=" << frameHasLow(idle);
            ok = false;
        } else {
            qInfo().noquote() << "PASS bootTransition->" << target << "settled frame carries no residual render flags";
        }
    }
    return ok;
}

// 8f：viewer 关闭后运动可恢复 cap；停掉运动再关 viewer 则不残留。
bool checkViewerCloseRestoresCaps(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    auto closeViewer = [](NativeScene &scene, double from, double &closedAt) {
        scene.viewerAction("close");
        for (int i = 1; i <= 60; ++i) {
            const double t = from + i / 60.0;
            scene.sample(t);
            if (!scene.viewerOpen()) {
                closedAt = t;
                return true;
            }
        }
        return false;
    };
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL viewerClose restore setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL viewerClose control: moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS viewerClose control: moving frame carries motionRenderCap=true";
        }
        scene.openViewer();
        if (!scene.viewerOpen()) {
            qCritical().noquote() << "FAIL viewerClose restore setup: openViewer() did not open the viewer";
            return false;
        }
        double t = 1.022;
        QJsonObject opened = scene.sample(t);
        for (int frame = 1; frame <= 30; ++frame) {
            t = 1.022 + frame / 60.0;
            opened = scene.sample(t);
        }
        if (opened.contains("motionRenderCap") || opened.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL viewerClose open: frame carried render flags"
                                  << "motionRenderCap=" << frameHasCap(opened)
                                  << "motionRenderLow=" << frameHasLow(opened);
            ok = false;
        } else {
            qInfo().noquote() << "PASS viewerClose open: frame carries no motionRenderCap";
        }
        double closedAt = t;
        if (!closeViewer(scene, t, closedAt)) {
            qCritical().noquote() << "FAIL viewerClose setup: viewer did not close";
            ok = false;
        } else {
            qInfo().noquote() << "PASS viewerClose: viewer closed at" << closedAt;
            scene.setArchiveGesture(false);
            scene.setArchiveGesture(true);
            scene.sample(closedAt);
            const auto resumed = scene.sample(closedAt + 1.0 / 60.0);
            if (!scene.viewerOpen() && frameHasCap(resumed)) {
                qInfo().noquote() << "PASS viewerClose restore: motion after close restores motionRenderCap=true";
            } else {
                qCritical().noquote() << "FAIL viewerClose restore: motion after close lacks motionRenderCap=true"
                                      << "viewerOpen=" << scene.viewerOpen() << "cap=" << frameHasCap(resumed);
                ok = false;
            }
            scene.setArchiveGesture(false);
            const auto idle = settle(scene, closedAt + 1.0 / 60.0, 360);
            if (idle.contains("motionRenderCap") || idle.contains("motionRenderLow")) {
                qCritical().noquote() << "FAIL viewerClose restore: settled frame carried residual flags";
                ok = false;
            } else {
                qInfo().noquote() << "PASS viewerClose restore: settled frame carries no residual flags";
            }
        }
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL viewerClose clear setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL viewerClose clear control: moving frame lacks motionRenderCap=true";
            ok = false;
        }
        scene.openViewer();
        double t = 1.022;
        scene.sample(t);
        for (int frame = 1; frame <= 10; ++frame) {
            t = 1.022 + frame / 60.0;
            scene.sample(t);
        }
        scene.setArchiveGesture(false);
        double closedAt = t;
        if (!closeViewer(scene, t, closedAt)) {
            qCritical().noquote() << "FAIL viewerClose clear setup: viewer did not close";
            ok = false;
        } else {
            const auto idle = settle(scene, closedAt, 360);
            if (idle.contains("motionRenderCap") || idle.contains("motionRenderLow")) {
                qCritical().noquote() << "FAIL viewerClose clear: stopped motion after close carried residual flags"
                                      << "motionRenderCap=" << frameHasCap(idle)
                                      << "motionRenderLow=" << frameHasLow(idle);
                ok = false;
            } else {
                qInfo().noquote() << "PASS viewerClose clear: stopped motion after close carries no residual flags";
            }
        }
    }
    return ok;
}

// 8g：非 boot（archive／detail）Engine 签名：motionRenderCap 翻转引起 geometryRevision 变化。
bool checkEngineModeCapFlipBumpsGeometryRevision(const QString &root, const QString &mode) {
    setRenderEnvironment(SupersamplePercent);
    Engine engine(root, true);
    if (!engine.ready()) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode << "setup: Engine not ready:" << engine.scene.failure;
        return false;
    }
    engine.scene.resize(1920, 1080);
    engine.scene.setDynamicResolution(true);
    engine.scene.setMode("archive");
    engine.scene.setArchiveColumns(trackColumns(), 7, 0);
    double t = 1.0;
    engine.wake();
    engine.step(t);
    if (mode == "archive") {
        engine.scene.setArchiveGesture(true);
    } else {
        engine.scene.setMode("detail");
    }
    bool found = false;
    for (int i = 1; i <= 45; ++i) {
        t = 1.0 + i / 60.0;
        engine.wake();
        engine.step(t);
        if (mode == "detail" && i == 20) {
            // 让唱片转场保持可观察；若已停稳，重新触发 archive→detail 转场。
            if (!frameHasCap(engine.frame())) {
                engine.scene.setMode("archive");
                engine.scene.setMode("detail");
            }
        }
        if (frameHasCap(engine.frame())) {
            found = true;
            break;
        }
    }
    if (!found) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode << "control: 200% motion frame never carried motionRenderCap=true; cannot test signature flip";
        return false;
    }
    qInfo().noquote() << "PASS engineCapFlip" << mode << "control: 200% motion frame carries motionRenderCap=true at t=" << t;
    bool ok = true;
    const quint64 revBefore = engine.geometryRevision();
    setRenderEnvironment(100);
    engine.wake();
    engine.step(t);
    const bool capOff = frameHasCap(engine.frame());
    const quint64 revOff = engine.geometryRevision();
    if (capOff) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode << "flip: 100% frame still carried motionRenderCap=true";
        ok = false;
    }
    if (revOff <= revBefore) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode
                              << "flip: motionRenderCap true->false did not change geometryRevision"
                              << "before=" << revBefore << "after=" << revOff << "cap=" << capOff;
        ok = false;
    } else {
        qInfo().noquote() << "PASS engineCapFlip" << mode
                          << "flip: motionRenderCap true->false bumped geometryRevision" << revBefore << "->" << revOff;
    }
    setRenderEnvironment(SupersamplePercent);
    engine.wake();
    engine.step(t);
    const bool capOn = frameHasCap(engine.frame());
    const quint64 revOn = engine.geometryRevision();
    if (!capOn) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode << "flip: 200% frame lacks motionRenderCap=true";
        ok = false;
    }
    if (revOn <= revOff) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode
                              << "flip: motionRenderCap false->true did not change geometryRevision"
                              << "before=" << revOff << "after=" << revOn << "cap=" << capOn;
        ok = false;
    } else {
        qInfo().noquote() << "PASS engineCapFlip" << mode
                          << "flip: motionRenderCap false->true bumped geometryRevision" << revOff << "->" << revOn;
    }
    setRenderEnvironment(100);
    engine.wake();
    engine.step(t);
    const bool capOff2 = frameHasCap(engine.frame());
    const quint64 revOff2 = engine.geometryRevision();
    if (capOff2) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode << "flip: 100% frame (second) carried motionRenderCap=true";
        ok = false;
    }
    if (revOff2 <= revOn) {
        qCritical().noquote() << "FAIL engineCapFlip" << mode
                              << "flip: motionRenderCap true->false (second) did not change geometryRevision"
                              << "before=" << revOn << "after=" << revOff2 << "cap=" << capOff2;
        ok = false;
    } else {
        qInfo().noquote() << "PASS engineCapFlip" << mode
                          << "flip: motionRenderCap true->false (second) bumped geometryRevision" << revOn << "->" << revOff2;
    }
    return ok;
}

// ===== P2 回归（PR #306 评审意见）：竖屏详情减弱动态下，motionRenderCap 封顶期间不得提前结算/冻结 =====

// 场景层：200% + 动态解析度 + 减弱动态，从 archive 进入竖屏 detail，逐帧核对
// motionRenderCap 与 detailSettled() 的不变式：封顶有效期间 detailSettled() 必须为 false，
// 封顶解除后必须收敛为 true（没有死锁）。
bool checkDetailSettlementWaitsForMotionCapRelease(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL detailSettlementCap setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        scene.resize(393, 852);
        scene.setDynamicResolution(true);
        scene.setArchiveColumns(trackColumns(), 7, 0);
        scene.setMode("archive");
        scene.reduced(true);
        double t = 1.0;
        for (int i = 0; i < 12; ++i) {
            t += 1.0 / 60.0;
            scene.sample(t, true, true);
        }
        scene.setMode("detail");
        int firstCap = -1;
        int lastCap = -1;
        int firstSettled = -1;
        int violations = 0;
        int settledWhileCappedAt = -1;
        for (int frame = 1; frame <= 120; ++frame) {
            t += 1.0 / 60.0;
            const auto sampled = scene.sample(t, true, true);
            const bool cap = sampled.value("motionRenderCap").toBool();
            const bool settled = scene.detailSettled();
            if (cap) {
                if (firstCap < 0) {
                    firstCap = frame;
                }
                lastCap = frame;
                if (settled) {
                    ++violations;
                    if (settledWhileCappedAt < 0) {
                        settledWhileCappedAt = frame;
                    }
                    if (violations <= 4) {
                        qCritical().noquote()
                            << "FAIL detailSettlementCap: frame" << frame
                            << "motionRenderCap=true but detailSettled()=true (settled before cap release)";
                    }
                }
            }
            if (settled && firstSettled < 0) {
                firstSettled = frame;
            }
        }
        if (firstCap < 0) {
            qCritical().noquote() << "FAIL detailSettlementCap control: 200% + dynamic on, reduced-motion detail enter never carried motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS detailSettlementCap control: motionRenderCap observed firstCap=" << firstCap
                              << "lastCap=" << lastCap << "firstSettled=" << firstSettled;
        }
        if (violations != 0) {
            qCritical().noquote() << "FAIL detailSettlementCap: detailSettled() became true on" << violations
                                  << "capped frame(s), first at frame" << settledWhileCappedAt
                                  << "(lastCap=" << lastCap << ")";
            ok = false;
        } else if (firstCap >= 0) {
            qInfo().noquote() << "PASS detailSettlementCap: detailSettled() stayed false on every capped frame";
        }
        if (firstSettled < 0) {
            qCritical().noquote() << "FAIL detailSettlementCap: detailSettled() never became true within 120 frames (deadlock?)";
            ok = false;
        } else if (firstCap >= 0 && firstSettled <= lastCap) {
            qCritical().noquote() << "FAIL detailSettlementCap: detailSettled()=true at frame" << firstSettled
                                  << "before cap released at frame" << lastCap;
            ok = false;
        } else {
            qInfo().noquote() << "PASS detailSettlementCap: detailSettled() converged at frame" << firstSettled
                              << "after cap released at frame" << lastCap;
        }
    }
    // 不变项对照：100% 输出与 dynamicResolution=false 时，减弱动态的详情仍应正常结算、不携带封顶。
    struct Control {
        int percent;
        bool dynamicResolution;
        const char *label;
    };
    const Control controls[] = {
        {100, true, "100% output"},
        {SupersamplePercent, false, "dynamicResolution=false"},
    };
    for (const auto &control : controls) {
        setRenderEnvironment(control.percent);
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL detailSettlementCap control (" << control.label << "): NativeScene not ready:" << scene.failure;
            return false;
        }
        scene.resize(393, 852);
        scene.setDynamicResolution(control.dynamicResolution);
        scene.setArchiveColumns(trackColumns(), 7, 0);
        scene.setMode("archive");
        scene.reduced(true);
        double t = 1.0;
        for (int i = 0; i < 12; ++i) {
            t += 1.0 / 60.0;
            scene.sample(t, true, true);
        }
        scene.setMode("detail");
        bool sawCap = false;
        int firstSettled = -1;
        for (int frame = 1; frame <= 120; ++frame) {
            t += 1.0 / 60.0;
            const auto sampled = scene.sample(t, true, true);
            if (sampled.value("motionRenderCap").toBool()) {
                sawCap = true;
            }
            if (scene.detailSettled() && firstSettled < 0) {
                firstSettled = frame;
            }
        }
        if (sawCap) {
            qCritical().noquote() << "FAIL detailSettlementCap" << control.label << "carried motionRenderCap on a reduced-motion detail";
            ok = false;
        }
        if (firstSettled < 0) {
            qCritical().noquote() << "FAIL detailSettlementCap" << control.label << "detailSettled() never became true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS detailSettlementCap" << control.label
                              << "detailSettled() reached at frame" << firstSettled << "with no motionRenderCap";
        }
    }
    return ok;
}

// Engine 层：竖屏 393×852，200% + 动态解析度 + 减弱动态 + 歌曲详情。
// motionRenderCap 仍有效的每一帧：detailSettled()==false 且 sceneLayerFrozen()==false；
// 封顶解除且其余条件满足后：detailSettled()==true 且最终进入 SceneLayer::Frozen（未死锁）。
bool checkPortraitReducedMotionDetailFreezeLifecycle(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    Engine engine(root, true);
    if (!engine.ready()) {
        qCritical().noquote() << "FAIL portraitDetailFreeze setup: Engine not ready:" << engine.scene.failure;
        return false;
    }
    auto &music = engine.app->music;
    auto &hud = engine.app->hud;
    engine.resize(393, 852);
    engine.scene.setDynamicResolution(true);
    engine.scene.setArchiveColumns(trackColumns(), 7, 0);
    music.current = MusicData::item("song", "song:track", "Track", "Artist");
    music.player.current = music.current;
    hud.reduced = true;
    engine.scene.reduced(true);
    engine.scene.setMode("archive");
    double t = 1.0;
    for (int i = 0; i < 12; ++i) {
        t += 1.0 / 60.0;
        engine.wake();
        engine.step(t);
    }
    engine.scene.setMode("detail");
    bool ok = true;
    int firstCap = -1;
    int lastCap = -1;
    int firstSettled = -1;
    int firstFrozen = -1;
    int settledCapViolations = 0;
    int frozenCapViolations = 0;
    int firstSettledWhileCapped = -1;
    int firstFrozenWhileCapped = -1;
    int frozenBeforeSettled = 0;
    bool sawSongPanel = false;
    for (int frame = 1; frame <= 120; ++frame) {
        t += 1.0 / 60.0;
        engine.wake();
        engine.step(t);
        const auto frameData = engine.frame();
        const bool cap = frameData.value("motionRenderCap").toBool();
        const bool settled = engine.scene.detailSettled();
        const bool frozen = engine.sceneLayerFrozen();
        if (hud.state().value("songPanelTop").isDouble()) {
            sawSongPanel = true;
        }
        if (cap) {
            if (firstCap < 0) {
                firstCap = frame;
            }
            lastCap = frame;
            if (settled) {
                ++settledCapViolations;
                if (firstSettledWhileCapped < 0) {
                    firstSettledWhileCapped = frame;
                }
                if (settledCapViolations <= 4) {
                    qCritical().noquote()
                        << "FAIL portraitDetailFreeze: frame" << frame
                        << "motionRenderCap=true but detailSettled()=true (early settle during cap)";
                }
            }
            if (frozen) {
                ++frozenCapViolations;
                if (firstFrozenWhileCapped < 0) {
                    firstFrozenWhileCapped = frame;
                }
                if (frozenCapViolations <= 4) {
                    qCritical().noquote()
                        << "FAIL portraitDetailFreeze: frame" << frame
                        << "motionRenderCap=true but sceneLayerFrozen()=true (froze while cap still active)";
                }
            }
        }
        if (settled && firstSettled < 0) {
            firstSettled = frame;
        }
        if (frozen) {
            if (firstFrozen < 0) {
                firstFrozen = frame;
            }
            if (!settled) {
                ++frozenBeforeSettled;
            }
        }
    }
    if (!sawSongPanel) {
        qCritical().noquote() << "FAIL portraitDetailFreeze setup: compact song detail never exposed songPanelTop; Engine compactSong path not exercised";
        ok = false;
    } else {
        qInfo().noquote() << "PASS portraitDetailFreeze setup: compact portrait song detail active (songPanelTop present)";
    }
    if (firstCap < 0) {
        qCritical().noquote() << "FAIL portraitDetailFreeze control: 200% + dynamic on + reduced motion never carried motionRenderCap=true";
        ok = false;
    } else {
        qInfo().noquote() << "PASS portraitDetailFreeze control: motionRenderCap observed firstCap=" << firstCap
                          << "lastCap=" << lastCap;
    }
    if (settledCapViolations != 0) {
        qCritical().noquote() << "FAIL portraitDetailFreeze: detailSettled()=true on" << settledCapViolations
                              << "capped frame(s), first at frame" << firstSettledWhileCapped
                              << "(lastCap=" << lastCap << ")";
        ok = false;
    } else if (firstCap >= 0) {
        qInfo().noquote() << "PASS portraitDetailFreeze: detailSettled() stayed false on every capped frame";
    }
    if (frozenCapViolations != 0) {
        qCritical().noquote() << "FAIL portraitDetailFreeze: sceneLayerFrozen()=true on" << frozenCapViolations
                              << "capped frame(s), first at frame" << firstFrozenWhileCapped
                              << "(lastCap=" << lastCap << ")";
        ok = false;
    } else if (firstCap >= 0) {
        qInfo().noquote() << "PASS portraitDetailFreeze: sceneLayerFrozen() stayed false on every capped frame";
    }
    if (firstSettled < 0) {
        qCritical().noquote() << "FAIL portraitDetailFreeze: detailSettled() never became true within 120 frames (deadlock?)";
        ok = false;
    } else if (firstCap >= 0 && firstSettled <= lastCap) {
        qCritical().noquote() << "FAIL portraitDetailFreeze: detailSettled()=true at frame" << firstSettled
                              << "before cap released at frame" << lastCap;
        ok = false;
    } else {
        qInfo().noquote() << "PASS portraitDetailFreeze: detailSettled() converged at frame" << firstSettled
                          << "after cap released at frame" << lastCap;
    }
    if (firstFrozen < 0) {
        qCritical().noquote() << "FAIL portraitDetailFreeze: Engine never entered SceneLayer::Frozen within 120 frames (deadlock?)";
        ok = false;
    } else if (firstSettled >= 0 && firstFrozen < firstSettled) {
        qCritical().noquote() << "FAIL portraitDetailFreeze: sceneLayerFrozen()=true at frame" << firstFrozen
                              << "before detailSettled() at frame" << firstSettled;
        ok = false;
    } else {
        qInfo().noquote() << "PASS portraitDetailFreeze: Engine entered SceneLayer::Frozen at frame" << firstFrozen
                          << "(detailSettled at frame" << firstSettled << ")";
    }
    if (frozenBeforeSettled != 0) {
        qCritical().noquote() << "FAIL portraitDetailFreeze: sceneLayerFrozen()=true on" << frozenBeforeSettled
                              << "frame(s) where detailSettled()=false";
        ok = false;
    }
    return ok;
}

bool checkRenderCapReviewExtensions(const QString &root) {
    const bool gateViewport = checkMotionRenderCapGateMatrixAndLowViewport();
    const bool freezeCapture = checkReviewFreezeAndCaptureOnlySuppressCap(root);
    const bool dynamicOffLow = checkDynamicResolutionSwitchAndOffLowScroll(root);
    const bool supersample = checkSupersampleVariantCaps(root);
    const bool transitions = checkBootTransitionClearsMotionFlags(root);
    const bool viewerClose = checkViewerCloseRestoresCaps(root);
    const bool engineArchive = checkEngineModeCapFlipBumpsGeometryRevision(root, "archive");
    const bool engineDetail = checkEngineModeCapFlipBumpsGeometryRevision(root, "detail");
    const bool detailSettlement = checkDetailSettlementWaitsForMotionCapRelease(root);
    const bool portraitFreeze = checkPortraitReducedMotionDetailFreezeLifecycle(root);
    const bool ok = gateViewport && freezeCapture && dynamicOffLow && supersample && transitions &&
                    viewerClose && engineArchive && engineDetail && detailSettlement && portraitFreeze;
    qInfo().noquote() << "MOTION RENDER CAP AUX SUMMARY (ISSUE 305):" << (ok ? "PASS" : "FAIL")
                      << "gateViewport=" << gateViewport << "freezeCapture=" << freezeCapture
                      << "dynamicOffLow=" << dynamicOffLow << "supersample=" << supersample
                      << "transitions=" << transitions << "viewerClose=" << viewerClose
                      << "engineArchive=" << engineArchive << "engineDetail=" << engineDetail
                      << "detailSettlement=" << detailSettlement << "portraitFreeze=" << portraitFreeze;
    return ok;
}
} // namespace

// 仅供本测试执行档链接 Engine.cpp：这些 app-only 符号不在手动驱动 Engine::step 的路径上。
bool runNativeHostChecks(const QString &) { return true; }
bool runNativeMusicChecks(const QString &) { return true; }
QImage renderReference(const QString &, const QJsonObject &, const QJsonObject &, const QImage &, QSize,
                       const SceneDrawBuffers &, quint64 *, const RhineRender::Settings *,
                       const QHash<QString, QColor> &) { return {}; }
void setWindowsRoundedCorners(QWindow *, bool) {}
namespace WindowsWindowSize {
void moveToScreen(QWindow &, QScreen &) {}
void dragFromFullscreen(QWindow &) {}
} // namespace WindowsWindowSize

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const QDir root(app.arguments().value(1));
    if (!root.exists("archive-cassette.json") || !root.exists("slots.json")) {
        qCritical().noquote() << "Missing native scene test resources under" << root.absolutePath();
        return 1;
    }
    const QString resourceRoot = root.absolutePath();
    const bool archiveCamera = checkArchiveCameraAndDiscMotionCaps(resourceRoot);
    const bool dynamicOff = checkDynamicResolutionOffSuppressesCap(resourceRoot);
    const bool fullHdOutput = checkOneHundredPercentOutputSuppressesCap(resourceRoot);
    const bool lowTier = checkLowTierFastScrollSuppressesCap(resourceRoot);
    const bool viewerOpen = checkViewerOpenSuppressesCap(resourceRoot);
    const bool viewportCoord = checkViewportCoordinateRegressionAt200Percent();
    const bool bootRevision = checkBootGeometryRevisionTracksCapFlip(resourceRoot);
    const bool reviewExtensions = checkRenderCapReviewExtensions(resourceRoot);
    const bool ok = archiveCamera && dynamicOff && fullHdOutput && lowTier && viewerOpen && viewportCoord &&
                    bootRevision && reviewExtensions;
    qInfo().noquote() << "MOTION RENDER CAP RESULT (ISSUE 305):" << (ok ? "PASS" : "FAIL")
                      << "archiveCamera=" << archiveCamera << "dynamicOff=" << dynamicOff
                      << "fullHdOutput=" << fullHdOutput << "lowTier=" << lowTier
                      << "viewerOpen=" << viewerOpen << "viewportCoord=" << viewportCoord
                      << "bootRevision=" << bootRevision << "reviewExtensions=" << reviewExtensions;
    return ok ? 0 : 1;
}
