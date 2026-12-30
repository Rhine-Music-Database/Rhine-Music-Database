// @rhine-test qt_performance_panel_regression ui.performance.show_details | 性能面板标题与详情展开
import QtQuick
import QtTest
import "../../qml"

Item {
    width: 402
    height: 520
    property string rhineFontFamily: "Helvetica"
    QtObject {
        id: profiler
        property bool visible: true
        property bool detailsEnabled: false
        property string headline: "60 FPS"
        property var renderDetails: ({backend: "Metal", gpu: "Apple", renderSize: "800 × 600",
                                      outputSize: "800 × 600", interpolation: "关闭"})
        property string details: ""
        property string transitionDetails: ""
        property string status: ""
        property bool sharesReports: true
        property bool reportShareEnabled: false
        property bool recording: false
        property string recordingAction: "录制"
    }
    PerformancePanel {
        id: panel
        topInset: 126
        bottomInset: 120
    }
    TestCase {
        name: "PerformancePanel"
        when: windowShown
        function test_headerAndDetails() {
            const card = findChild(panel, "performanceCard");
            const audio = findChild(panel, "performanceAudioDetails");
            const transition = findChild(panel, "performanceTransitionDetails");
            tryCompare(card, "y", 126);
            mouseClick(card, 30, 20);
            tryCompare(panel, "expanded", true);
            waitForRendering(panel);
            compare(panel.cardBounds.y, 126);
            verify(!audio.visible && !transition.visible);
            verify(findChild(panel, "performanceDetails").contentHeight > 100);
            verify(card.y + card.height <= panel.height - panel.bottomInset);
            profiler.details = "音频输出";
            profiler.transitionDetails = "下一首";
            tryCompare(audio, "visible", true);
            tryCompare(transition, "visible", true);
            panel.topInset = 12;
            tryCompare(card, "y", 12);
            mouseClick(card, 30, 20);
            tryCompare(panel, "expanded", false);
        }
    }
}
