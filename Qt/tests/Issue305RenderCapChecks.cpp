#include "Engine.h"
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

// 與 DiscLabelCacheChecks 的 archive 相機片段相同：先停穩，再啟動 overview 手勢推進一拍。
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

// 契約 §6 第 1 條：200% 超採樣、動態解析度開啟，相機或唱片運動時發出 motionRenderCap，停穩不帶。
bool checkItem1(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item1 setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        if (!moving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL item1: 200% + dynamic on, archive camera moving: frame lacks motionRenderCap=true"
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS item1a: archive camera motion carries motionRenderCap=true at 200%";
        }
        const auto idle = settle(scene, 1.006);
        if (idle.contains("motionRenderCap")) {
            qCritical().noquote() << "FAIL item1a: settled archive frame still carries motionRenderCap";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item1a: settled archive frame carries no motionRenderCap";
        }
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item1b setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setMode("detail");
        const auto discMoving = scene.sample(1.016);
        if (!discMoving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL item1b: 200% + dynamic on, disc transition moving: frame lacks motionRenderCap=true"
                                  << "mode=" << discMoving.value("mode").toString()
                                  << "motionRenderLow=" << discMoving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS item1b: disc transition motion carries motionRenderCap=true at 200%";
        }
        if (discMoving.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL item1b: disc transition (cap tier) unexpectedly carried motionRenderLow";
            ok = false;
        }
    }
    return ok;
}

// 契約 §6 第 2 條：動態解析度關閉時不帶 motionRenderCap。
bool checkItem2(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item2 setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene, SupersamplePercent, false);
        const auto moving = gestureMotionFrame(scene);
        if (moving.contains("motionRenderCap") || moving.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL item2: dynamic resolution off, moving frame carried motion render flags"
                                  << "motionRenderCap=" << moving.value("motionRenderCap").toBool()
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS item2: dynamic resolution off, moving frame carries no motionRenderCap";
        }
    }
    {
        // 正面對照：同一組環境下把動態解析度打開，基線也必須在此失敗（缺 motionRenderCap）。
        NativeScene scene(root);
        if (!scene.ready()) {
            return false;
        }
        prepareArchive(scene, SupersamplePercent, true);
        const auto moving = gestureMotionFrame(scene);
        if (!moving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL item2 control: dynamic resolution on, moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item2 control: dynamic resolution on, moving frame carries motionRenderCap=true";
        }
    }
    return ok;
}

// 契約 §6 第 3 條：100% 輸出時不帶 motionRenderCap。
bool checkItem3(const QString &root) {
    bool ok = true;
    {
        setRenderEnvironment(100);
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item3 setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        if (moving.contains("motionRenderCap") || moving.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL item3: 100% output, moving frame carried motion render flags"
                                  << "motionRenderCap=" << moving.value("motionRenderCap").toBool()
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS item3: 100% output, moving frame carries no motionRenderCap";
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
            qCritical().noquote() << "FAIL item3 control: 200% output, moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item3 control: 200% output, moving frame carries motionRenderCap=true";
        }
    }
    return ok;
}

// 契約 §6 第 4 條：低檔（60%）生效時只帶 motionRenderLow，不帶 motionRenderCap。
bool checkItem4(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        // 正面對照：非低檔運動必須有 motionRenderCap。
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item4 setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        if (!moving.value("motionRenderCap").toBool()) {
            qCritical().noquote() << "FAIL item4 control: 200% cap-tier motion lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item4 control: 200% cap-tier motion carries motionRenderCap=true";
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
            qCritical().noquote() << "FAIL item4 setup: fast archive scroll did not lock motionRenderLow=true";
            ok = false;
        } else if (moving.contains("motionRenderCap")) {
            qCritical().noquote() << "FAIL item4: low-tier (60%) frame carried motionRenderCap"
                                  << "motionRenderLow=" << moving.value("motionRenderLow").toBool()
                                  << "motionRenderCap=" << moving.value("motionRenderCap").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS item4: low-tier frame carries motionRenderLow=true and no motionRenderCap";
        }
        scene.setArchiveGesture(false);
        scene.setArchiveScrolling(false);
        const auto idle = settle(scene, 11.15, 360);
        if (idle.contains("motionRenderLow") || idle.contains("motionRenderCap")) {
            qCritical().noquote() << "FAIL item4: rest frame after low-tier motion carried render flags"
                                  << "motionRenderLow=" << idle.value("motionRenderLow").toBool()
                                  << "motionRenderCap=" << idle.value("motionRenderCap").toBool();
            ok = false;
        } else {
            qInfo().noquote() << "PASS item4: rest frame after low-tier motion carries no motion flags";
        }
    }
    return ok;
}

// 契約 §6 第 5 條：viewer 開啟時不帶 motionRenderCap。
bool checkItem5(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    NativeScene scene(root);
    if (!scene.ready()) {
        qCritical().noquote() << "FAIL item5 setup: NativeScene not ready:" << scene.failure;
        return false;
    }
    prepareArchive(scene);
    const auto moving = gestureMotionFrame(scene);
    if (!moving.value("motionRenderCap").toBool()) {
        qCritical().noquote() << "FAIL item5 control: moving frame before opening viewer lacks motionRenderCap=true";
        ok = false;
    } else {
        qInfo().noquote() << "PASS item5 control: moving frame before opening viewer carries motionRenderCap=true";
    }
    scene.openViewer();
    if (!scene.viewerOpen()) {
        qCritical().noquote() << "FAIL item5 setup: openViewer() did not open the viewer";
        return false;
    }
    QJsonObject opened = scene.sample(1.022);
    for (int frame = 1; frame <= 30; ++frame) {
        opened = scene.sample(1.022 + frame / 60.0);
    }
    if (opened.isEmpty() || opened.contains("motionRenderCap") || opened.contains("motionRenderLow")) {
        qCritical().noquote() << "FAIL item5: viewer-open frame carried motion render flags"
                              << "empty=" << opened.isEmpty()
                              << "viewerOpen=" << scene.viewerOpen()
                              << "motionRenderCap=" << opened.value("motionRenderCap").toBool()
                              << "motionRenderLow=" << opened.value("motionRenderLow").toBool();
        ok = false;
    } else {
        qInfo().noquote() << "PASS item5: viewer-open frame carries no motionRenderCap";
    }
    return ok;
}

// 契約 §6 第 6 條：RhiScene 視口上限（純函數鉤子 motionRenderExtent + 既有 motionRenderViewport 組合）。
bool checkItem6() {
    bool ok = true;
#ifdef RHINE_RENDER_MOTION_EXTENT_HOOK
    const QSize output(2561, 1529);
    const QSize target(5122, 3058); // 200% 超採樣目標尺寸
    const QSize cappedExtent = RhineRender::motionRenderExtent(target, output, false, true);
    if (cappedExtent.width() > output.width() || cappedExtent.height() > output.height()) {
        qCritical().noquote() << "FAIL item6: cap=true extent exceeds 100% output pixels"
                              << "extent=" << cappedExtent << "output=" << output;
        ok = false;
    }
    const QRect cappedVp = RhineRender::motionRenderViewport(cappedExtent, output, false, false);
    if (cappedVp.size() != output) {
        qCritical().noquote() << "FAIL item6: 200% + cap=true viewport is not 100% output"
                              << "viewport=" << cappedVp << "output=" << output;
        ok = false;
    } else if (ok) {
        qInfo().noquote() << "PASS item6: 200% + cap=true yields 100% viewport" << cappedVp;
    }
    const QSize uncappedExtent = RhineRender::motionRenderExtent(target, output, false, false);
    const QRect uncappedVp = RhineRender::motionRenderViewport(uncappedExtent, output, false, false);
    if (uncappedExtent != target || uncappedVp.size() != target) {
        qCritical().noquote() << "FAIL item6: 200% + cap=false viewport is not 200% full size"
                              << "extent=" << uncappedExtent << "viewport=" << uncappedVp.size()
                              << "target=" << target;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item6: 200% + cap=false yields 200% viewport" << uncappedVp.size();
    }
    const QSize lowExtent = RhineRender::motionRenderExtent(target, output, true, true);
    const QRect lowVp = RhineRender::motionRenderViewport(lowExtent, output, true, false);
    const QRect existingLowVp = RhineRender::motionRenderViewport(target, output, true, false);
    const QSize expectedLow(qRound(output.width() * 0.6), qRound(output.height() * 0.6));
    if (lowExtent != target || lowVp != existingLowVp || lowVp.size() != expectedLow) {
        qCritical().noquote() << "FAIL item6: low=true viewport changed from the existing 60% path"
                              << "extent=" << lowExtent << "viewport=" << lowVp
                              << "existing=" << existingLowVp << "expectedLow=" << expectedLow;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item6: low=true keeps existing 60% viewport" << lowVp.size();
    }
#else
    qCritical().noquote() << "FAIL item6: RenderModePolicy.h lacks RHINE_RENDER_MOTION_EXTENT_HOOK / RhineRender::motionRenderExtent; RhiScene viewport cap has no runnable seam";
    ok = false;
#endif
    return ok;
}

// 契約 §6 第 7 條：Engine 簽名把 motionRenderCap 翻轉視為不穩定，geometryRevision 必須變化。
bool checkItem7(const QString &root) {
    // 100% 時 boot 模式不帶 motionRenderCap；200% 時 boot 條件使它帶上，翻轉期間其餘簽名欄位靜止。
    setRenderEnvironment(100);
    Engine engine(root, true);
    if (!engine.ready()) {
        qCritical().noquote() << "FAIL item7 setup: Engine not ready:" << engine.scene.failure;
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
        qCritical().noquote() << "FAIL item7 setup: boot frame never stabilized; geometryRevision=" << revision;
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
        qCritical().noquote() << "FAIL item7: 200% boot frame lacks motionRenderCap=true (cap did not flip on)";
        ok = false;
    }
    if (afterUp <= beforeUp) {
        qCritical().noquote() << "FAIL item7: motionRenderCap false->true did not change geometryRevision"
                              << "before=" << beforeUp << "after=" << afterUp << "cap=" << capUp;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item7: motionRenderCap false->true bumped geometryRevision" << beforeUp << "->" << afterUp;
    }
    setRenderEnvironment(100);
    engine.scene.setMode("boot");
    engine.step(time);
    const quint64 afterDown = engine.geometryRevision();
    const bool capDown = engine.frame().value("motionRenderCap").toBool();
    if (capDown) {
        qCritical().noquote() << "FAIL item7: 100% boot frame unexpectedly carries motionRenderCap=true";
        ok = false;
    }
    if (afterDown <= afterUp) {
        qCritical().noquote() << "FAIL item7: motionRenderCap true->false did not change geometryRevision"
                              << "before=" << afterUp << "after=" << afterDown << "cap=" << capDown;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item7: motionRenderCap true->false bumped geometryRevision" << afterUp << "->" << afterDown;
    }
    return ok;
}

// ===== 契約 §6 第 8 條（F-004 審查補充）=====

bool frameHasCap(const QJsonObject &frame) {
    return frame.value("motionRenderCap").toBool();
}

bool frameHasLow(const QJsonObject &frame) {
    return frame.value("motionRenderLow").toBool();
}

// 8a：motionRenderCapGate 全組合（64 種）＋ motionRenderViewport yUp=true 路徑。
bool checkItem8GateAndViewport() {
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
                qCritical().noquote() << "FAIL item8 gate: combination mismatch"
                                      << "dynamic=" << dynamicResolution << "freeze=" << freeze
                                      << "captureOnly=" << captureOnly << "viewerOpen=" << viewerOpen
                                      << "boot=" << boot << "motionCap=" << motionCap
                                      << "expected=" << expected << "actual=" << actual;
            }
        }
    }
    if (mismatches != 0) {
        qCritical().noquote() << "FAIL item8 gate: motionRenderCapGate mismatched" << mismatches << "of 64 combinations";
        ok = false;
    } else {
        qInfo().noquote() << "PASS item8 gate: motionRenderCapGate matched all 64 combinations";
    }
#else
    qCritical().noquote() << "FAIL item8 gate: RenderModePolicy.h lacks RHINE_RENDER_MOTION_CAP_GATE_HOOK / RhineRender::motionRenderCapGate";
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
        qCritical().noquote() << "FAIL item8 viewport yUp: low viewport wrong"
                              << "up=" << up << "expectedUp=" << expectedUp
                              << "down=" << down << "expectedDown=" << expectedDown;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item8 viewport yUp=true low viewport" << up
                          << "and yUp=false" << down;
    }
    return ok;
}

// 8b：freeze（review freeze）與 captureOnly 抑制 motionRenderCap，解除後恢復。
bool checkItem8FreezeAndCapture(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item8 freeze setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        if (!scene.review("boot")) {
            qCritical().noquote() << "FAIL item8 freeze setup: review(\"boot\") failed:" << scene.failure;
            ok = false;
        } else {
            const auto frozen = scene.sample(2.2);
            if (!frozen.value("reference").toBool()) {
                qCritical().noquote() << "FAIL item8 freeze setup: review frame did not set reference=true";
                ok = false;
            }
            if (frozen.contains("motionRenderCap") || frozen.contains("motionRenderLow")) {
                qCritical().noquote() << "FAIL item8 freeze: frozen boot frame carried render flags"
                                      << "motionRenderCap=" << frameHasCap(frozen)
                                      << "motionRenderLow=" << frameHasLow(frozen);
                ok = false;
            } else {
                qInfo().noquote() << "PASS item8 freeze: frozen boot frame carries no motionRenderCap";
            }
            scene.setMode("boot");
            const auto control = scene.sample(2.2);
            if (!frameHasCap(control)) {
                qCritical().noquote() << "FAIL item8 freeze control: boot frame after unfreeze lacks motionRenderCap=true";
                ok = false;
            } else {
                qInfo().noquote() << "PASS item8 freeze control: boot frame after unfreeze carries motionRenderCap=true";
            }
        }
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item8 capture setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL item8 capture control: moving archive frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 capture control: moving archive frame carries motionRenderCap=true";
        }
        scene.captureOnly(true);
        const auto captured = scene.sample(1.012);
        if (captured.contains("motionRenderCap") || captured.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL item8 captureOnly: captured frame carried render flags"
                                  << "motionRenderCap=" << frameHasCap(captured)
                                  << "motionRenderLow=" << frameHasLow(captured);
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 captureOnly: captured frame carries no motionRenderCap";
        }
        scene.captureOnly(false);
        const auto resumed = scene.sample(1.018);
        if (!frameHasCap(resumed)) {
            qCritical().noquote() << "FAIL item8 captureOnly release: moving frame after captureOnly(false) lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 captureOnly release: cap restored after captureOnly(false)";
        }
        scene.setArchiveGesture(false);
        settle(scene, 1.018, 360);
    }
    return ok;
}

// 8c：運動中切 dynamic-resolution（off/on）＋ dynamic off 與 fast scroll（low 觸發路徑）組合。
bool checkItem8DynamicSwitchAndOffLow(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item8 dynamic switch setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL item8 dynamic switch control: moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 dynamic switch control: moving frame carries motionRenderCap=true";
        }
        scene.setDynamicResolution(false);
        const auto off = scene.sample(1.012);
        if (off.contains("motionRenderCap") || off.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL item8 dynamic switch: dynamic off during motion carried render flags"
                                  << "motionRenderCap=" << frameHasCap(off)
                                  << "motionRenderLow=" << frameHasLow(off);
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 dynamic switch: dynamic off during motion clears motionRenderCap";
        }
        scene.setDynamicResolution(true);
        const auto on = scene.sample(1.018);
        if (!frameHasCap(on)) {
            qCritical().noquote() << "FAIL item8 dynamic switch: dynamic on during motion did not restore motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 dynamic switch: dynamic on during motion restores motionRenderCap=true";
        }
        scene.setArchiveGesture(false);
        settle(scene, 1.018, 360);
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item8 dynamic off+low setup: NativeScene not ready:" << scene.failure;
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
            qCritical().noquote() << "FAIL item8 dynamic off+low: fast scroll with dynamic off carried render flags"
                                  << "motionRenderCap=" << frameHasCap(moving)
                                  << "motionRenderLow=" << frameHasLow(moving);
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 dynamic off+low: fast scroll carries neither motionRenderLow nor motionRenderCap";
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
            qCritical().noquote() << "FAIL item8 dynamic off+low control: dynamic on moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 dynamic off+low control: dynamic on moving frame carries motionRenderCap=true";
        }
    }
    return ok;
}

// 8d：125% 與 supersample>1 超採樣，以及 100%×1 對照。
bool checkItem8SupersampleVariants(const QString &root) {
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
            qCritical().noquote() << "FAIL item8 supersample setup (" << variant.label << "): NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        const auto moving = gestureMotionFrame(scene);
        const bool cap = frameHasCap(moving);
        if (cap != variant.expectCap) {
            qCritical().noquote() << "FAIL item8 supersample" << variant.label
                                  << "expected motionRenderCap=" << variant.expectCap << "actual=" << cap;
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 supersample" << variant.label
                              << (cap ? "carries motionRenderCap=true" : "carries no motionRenderCap");
        }
    }
    return ok;
}

// 8e：boot→archive／detail 切換後停穩，不殘留 motionRenderCap／motionRenderLow。
bool checkItem8BootTransitions(const QString &root) {
    setRenderEnvironment(SupersamplePercent);
    bool ok = true;
    for (const QString &target : {QString("archive"), QString("detail")}) {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item8 boot->" << target << "setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        scene.resize(1920, 1080);
        scene.setDynamicResolution(true);
        scene.setMode("boot");
        const auto bootFrame = scene.sample(5.0);
        if (!frameHasCap(bootFrame)) {
            qCritical().noquote() << "FAIL item8 boot->" << target << " control: boot frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 boot->" << target << " control: boot frame carries motionRenderCap=true";
        }
        scene.setMode(target);
        if (target == "archive") {
            scene.setArchiveColumns(trackColumns(), 7, 0);
        }
        scene.sample(5.1);
        const auto idle = settle(scene, 5.1, 360);
        if (idle.contains("motionRenderCap") || idle.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL item8 boot->" << target
                                  << " settled frame carried residual render flags"
                                  << "motionRenderCap=" << frameHasCap(idle)
                                  << "motionRenderLow=" << frameHasLow(idle);
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 boot->" << target << " settled frame carries no residual render flags";
        }
    }
    return ok;
}

// 8f：viewer 關閉後運動可恢復 cap；停掉運動再關 viewer 則不殘留。
bool checkItem8ViewerClose(const QString &root) {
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
            qCritical().noquote() << "FAIL item8 viewer restore setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL item8 viewer restore control: moving frame lacks motionRenderCap=true";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 viewer restore control: moving frame carries motionRenderCap=true";
        }
        scene.openViewer();
        if (!scene.viewerOpen()) {
            qCritical().noquote() << "FAIL item8 viewer restore setup: openViewer() did not open the viewer";
            return false;
        }
        double t = 1.022;
        QJsonObject opened = scene.sample(t);
        for (int frame = 1; frame <= 30; ++frame) {
            t = 1.022 + frame / 60.0;
            opened = scene.sample(t);
        }
        if (opened.contains("motionRenderCap") || opened.contains("motionRenderLow")) {
            qCritical().noquote() << "FAIL item8 viewer open: frame carried render flags"
                                  << "motionRenderCap=" << frameHasCap(opened)
                                  << "motionRenderLow=" << frameHasLow(opened);
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 viewer open: frame carries no motionRenderCap";
        }
        double closedAt = t;
        if (!closeViewer(scene, t, closedAt)) {
            qCritical().noquote() << "FAIL item8 viewer close setup: viewer did not close";
            ok = false;
        } else {
            qInfo().noquote() << "PASS item8 viewer close: viewer closed at" << closedAt;
            scene.setArchiveGesture(false);
            scene.setArchiveGesture(true);
            scene.sample(closedAt);
            const auto resumed = scene.sample(closedAt + 1.0 / 60.0);
            if (!scene.viewerOpen() && frameHasCap(resumed)) {
                qInfo().noquote() << "PASS item8 viewer close restore: motion after close restores motionRenderCap=true";
            } else {
                qCritical().noquote() << "FAIL item8 viewer close restore: motion after close lacks motionRenderCap=true"
                                      << "viewerOpen=" << scene.viewerOpen() << "cap=" << frameHasCap(resumed);
                ok = false;
            }
            scene.setArchiveGesture(false);
            const auto idle = settle(scene, closedAt + 1.0 / 60.0, 360);
            if (idle.contains("motionRenderCap") || idle.contains("motionRenderLow")) {
                qCritical().noquote() << "FAIL item8 viewer close restore: settled frame carried residual flags";
                ok = false;
            } else {
                qInfo().noquote() << "PASS item8 viewer close restore: settled frame carries no residual flags";
            }
        }
    }
    {
        NativeScene scene(root);
        if (!scene.ready()) {
            qCritical().noquote() << "FAIL item8 viewer clear setup: NativeScene not ready:" << scene.failure;
            return false;
        }
        prepareArchive(scene);
        scene.setArchiveGesture(true);
        scene.sample(1.0);
        const auto moving = scene.sample(1.006);
        if (!frameHasCap(moving)) {
            qCritical().noquote() << "FAIL item8 viewer clear control: moving frame lacks motionRenderCap=true";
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
            qCritical().noquote() << "FAIL item8 viewer clear setup: viewer did not close";
            ok = false;
        } else {
            const auto idle = settle(scene, closedAt, 360);
            if (idle.contains("motionRenderCap") || idle.contains("motionRenderLow")) {
                qCritical().noquote() << "FAIL item8 viewer clear: stopped motion after close carried residual flags"
                                      << "motionRenderCap=" << frameHasCap(idle)
                                      << "motionRenderLow=" << frameHasLow(idle);
                ok = false;
            } else {
                qInfo().noquote() << "PASS item8 viewer clear: stopped motion after close carries no residual flags";
            }
        }
    }
    return ok;
}

// 8g：非 boot（archive／detail）Engine 簽名：motionRenderCap 翻轉引起 geometryRevision 變化。
bool checkItem8EngineFlip(const QString &root, const QString &mode) {
    setRenderEnvironment(SupersamplePercent);
    Engine engine(root, true);
    if (!engine.ready()) {
        qCritical().noquote() << "FAIL item8 Engine" << mode << "setup: Engine not ready:" << engine.scene.failure;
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
            // 讓唱片轉場保持可觀察；若已停穩，重新觸發 archive→detail 轉場。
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
        qCritical().noquote() << "FAIL item8 Engine" << mode << "control: 200% motion frame never carried motionRenderCap=true; cannot test signature flip";
        return false;
    }
    qInfo().noquote() << "PASS item8 Engine" << mode << "control: 200% motion frame carries motionRenderCap=true at t=" << t;
    bool ok = true;
    const quint64 revBefore = engine.geometryRevision();
    setRenderEnvironment(100);
    engine.wake();
    engine.step(t);
    const bool capOff = frameHasCap(engine.frame());
    const quint64 revOff = engine.geometryRevision();
    if (capOff) {
        qCritical().noquote() << "FAIL item8 Engine" << mode << " flip: 100% frame still carried motionRenderCap=true";
        ok = false;
    }
    if (revOff <= revBefore) {
        qCritical().noquote() << "FAIL item8 Engine" << mode
                              << " flip: motionRenderCap true->false did not change geometryRevision"
                              << "before=" << revBefore << "after=" << revOff << "cap=" << capOff;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item8 Engine" << mode
                          << " flip: motionRenderCap true->false bumped geometryRevision" << revBefore << "->" << revOff;
    }
    setRenderEnvironment(SupersamplePercent);
    engine.wake();
    engine.step(t);
    const bool capOn = frameHasCap(engine.frame());
    const quint64 revOn = engine.geometryRevision();
    if (!capOn) {
        qCritical().noquote() << "FAIL item8 Engine" << mode << " flip: 200% frame lacks motionRenderCap=true";
        ok = false;
    }
    if (revOn <= revOff) {
        qCritical().noquote() << "FAIL item8 Engine" << mode
                              << " flip: motionRenderCap false->true did not change geometryRevision"
                              << "before=" << revOff << "after=" << revOn << "cap=" << capOn;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item8 Engine" << mode
                          << " flip: motionRenderCap false->true bumped geometryRevision" << revOff << "->" << revOn;
    }
    setRenderEnvironment(100);
    engine.wake();
    engine.step(t);
    const bool capOff2 = frameHasCap(engine.frame());
    const quint64 revOff2 = engine.geometryRevision();
    if (capOff2) {
        qCritical().noquote() << "FAIL item8 Engine" << mode << " flip: 100% frame (second) carried motionRenderCap=true";
        ok = false;
    }
    if (revOff2 <= revOn) {
        qCritical().noquote() << "FAIL item8 Engine" << mode
                              << " flip: motionRenderCap true->false (second) did not change geometryRevision"
                              << "before=" << revOn << "after=" << revOff2 << "cap=" << capOff2;
        ok = false;
    } else {
        qInfo().noquote() << "PASS item8 Engine" << mode
                          << " flip: motionRenderCap true->false (second) bumped geometryRevision" << revOn << "->" << revOff2;
    }
    return ok;
}

bool checkItem8(const QString &root) {
    const bool gateViewport = checkItem8GateAndViewport();
    const bool freezeCapture = checkItem8FreezeAndCapture(root);
    const bool dynamicOffLow = checkItem8DynamicSwitchAndOffLow(root);
    const bool supersample = checkItem8SupersampleVariants(root);
    const bool transitions = checkItem8BootTransitions(root);
    const bool viewerClose = checkItem8ViewerClose(root);
    const bool engineArchive = checkItem8EngineFlip(root, "archive");
    const bool engineDetail = checkItem8EngineFlip(root, "detail");
    const bool ok = gateViewport && freezeCapture && dynamicOffLow && supersample && transitions &&
                    viewerClose && engineArchive && engineDetail;
    qInfo().noquote() << "ITEM8 SUMMARY:" << (ok ? "PASS" : "FAIL")
                      << "gateViewport=" << gateViewport << "freezeCapture=" << freezeCapture
                      << "dynamicOffLow=" << dynamicOffLow << "supersample=" << supersample
                      << "transitions=" << transitions << "viewerClose=" << viewerClose
                      << "engineArchive=" << engineArchive << "engineDetail=" << engineDetail;
    return ok;
}
} // namespace

// 僅供本測試執行檔連結 Engine.cpp：這些 app-only 符號不在手動驅動 Engine::step 的路徑上。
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
    bool ok = true;
    const bool item1 = checkItem1(resourceRoot);
    const bool item2 = checkItem2(resourceRoot);
    const bool item3 = checkItem3(resourceRoot);
    const bool item4 = checkItem4(resourceRoot);
    const bool item5 = checkItem5(resourceRoot);
    const bool item6 = checkItem6();
    const bool item7 = checkItem7(resourceRoot);
    const bool item8 = checkItem8(resourceRoot);
    ok = item1 && item2 && item3 && item4 && item5 && item6 && item7 && item8;
    qInfo().noquote() << "ISSUE305 RESULT:" << (ok ? "PASS" : "FAIL")
                      << "item1=" << item1 << "item2=" << item2 << "item3=" << item3
                      << "item4=" << item4 << "item5=" << item5 << "item6=" << item6 << "item7=" << item7
                      << "item8=" << item8;
    return ok ? 0 : 1;
}
