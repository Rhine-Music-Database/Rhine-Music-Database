// @rhine-test qt_result_list_input_regression ui.results.route_input | 结果列表输入事件分发
import QtQuick
import QtTest
import "../../qml"

Item {
    id: surface
    width: 400
    height: 240
    property bool compactLayout: false
    property real stageScale: 1
    QtObject {
        id: panel
        property var state: ({resultListHasRows: true, searchListX: 40, searchListY: 50,
                              searchListWidth: 320, searchListHeight: 150, modalOffset: 10})
        property var hits: []
        property string lastAction: ""
        property real distance: 0
        property var sequence: []
        function railPointer(type, x, y) {
            if (type === "pointerdown" && (x < 326 || x > 346 || y < 60 || y > 210))
                return false;
            sequence.push(type);
            return true;
        }
        function pointer() {}
        function action(route) { lastAction = route; }
        function wheelInput(x, y, delta, angle) { distance += delta; }
    }
    ResultListInput { stage: surface; inputSurface: surface; backend: panel }
    MouseArea {
        x: 300
        y: 125
        width: 60
        height: 75
        onPressed: panel.action("detail:copy")
    }
    ScrollRailInput { backend: panel; stageScale: surface.stageScale }
    TestCase {
        name: "ResultListInput"
        when: windowShown
        function init() {
            panel.distance = 0;
            panel.lastAction = "";
            panel.hits = [{x: 150, y: 50, width: 90, height: 72, action: "music:hide-playlist:2:abc"},
                          {x: 150, y: 122, width: 90, height: 72, action: "music:restore-hidden-playlist:abc"},
                          {x: 250, y: 50, width: 90, height: 72, action: "music:result:2:0"}];
        }
        function test_railPriority() {
            panel.sequence = [];
            mousePress(surface, 335, 95);
            mouseMove(surface, 280, 172);
            mouseRelease(surface, 280, 172);
            compare(panel.sequence.join(","), "pointerdown,pointermove,pointerup");
            compare(panel.distance, 0);
            compare(panel.lastAction, "");
        }
        function test_railOverCopy() {
            panel.sequence = [];
            mouseClick(surface, 335, 165);
            compare(panel.lastAction, "");
            compare(panel.sequence.join(","), "pointerdown,pointerup");
            mouseClick(surface, 310, 165);
            compare(panel.lastAction, "detail:copy");
        }
        function test_hide() {
            mouseClick(surface, 190, 95);
            compare(panel.lastAction, "music:hide-playlist:2:abc");
        }
        function test_restore() {
            mouseClick(surface, 190, 165);
            compare(panel.lastAction, "music:restore-hidden-playlist:abc");
        }
        function test_open() {
            mouseClick(surface, 280, 95);
            compare(panel.lastAction, "music:result:2:0");
        }
        function test_crossingButtonsDoesNotToggle() {
            mousePress(surface, 280, 95);
            mouseRelease(surface, 190, 95);
            compare(panel.lastAction, "");
        }
        function test_dragDoesNotToggle() {
            mousePress(surface, 190, 95);
            mouseMove(surface, 190, 120);
            mouseRelease(surface, 190, 120);
            verify(panel.distance !== 0);
            compare(panel.lastAction, "");
        }
    }
}
