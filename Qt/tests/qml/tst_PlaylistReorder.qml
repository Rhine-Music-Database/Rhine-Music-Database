// @rhine-test qt_playlist_reorder_regression ui.playlist.drag_tracks | 歌单选择与拖动排序
import QtQuick
import QtTest
import "../../qml"

Item {
    id: surface
    width: 393
    height: 340
    property bool compactLayout: true
    property real stageScale: 1
    property bool ios: true
    function focusInputLayer() {}

    QtObject {
        id: panel
        property var state: ({
            mode: "detail", lyricsMode: false, commentsMode: false, playlistSelecting: true, compactUnit: 1,
            compactScrollRect: {x: 0, y: 80, width: 393, height: 204}
        })
        property string route: ""
        property real scroll: 0
        property int revision: 1
        property var hits: [].concat(...[0, 1, 2].map(row => [
            {x: 20, y: 80 + row * 68, width: 305, height: 68, action: "playlist:check:" + revision + ":" + row},
            {x: 325, y: 80 + row * 68, width: 48, height: 68, action: "playlist:grip:" + revision + ":" + row}
        ]))
        function action(value) { route = value; }
        function stopCompactFlick() { return false; }
        function dragCompactScroll(delta) { scroll += delta; }
        function flickCompactScroll() {}
        function wheelInput(x, y, delta) { scroll -= delta; }
    }

    TouchInput {
        stage: surface
        backend: panel
    }

    TestCase {
        name: "PlaylistReorder"
        when: windowShown
        function init() {
            panel.revision = 1;
            panel.route = "";
            panel.scroll = 0;
            surface.compactLayout = true;
        }
        function test_touch() {
            const sequence = touchEvent(surface);
            sequence.press(0, surface, 345, 110).commit();
            sequence.move(0, surface, 345, 185).commit();
            sequence.release(0, surface, 345, 247).commit();
            compare(panel.route, "playlist:move:1:0:2");
            compare(panel.scroll, 0);
        }
        function test_wideTouch() {
            surface.compactLayout = false;
            test_touch();
        }
        function test_edgeScroll() {
            mousePress(surface, 345, 110);
            mouseMove(surface, 345, 275);
            tryVerify(() => panel.scroll > 0);
            mouseRelease(surface, 345, 275);
            compare(panel.route, "playlist:move:1:0:2");
        }
        function test_body() {
            mouseClick(surface, 90, 118);
            compare(panel.route, "playlist:check:1:0");
            panel.route = "";
            mouseDrag(surface, 90, 118, 0, 90);
            verify(panel.scroll !== 0);
            compare(panel.route, "");
        }
        function test_mouse() {
            surface.compactLayout = false;
            mouseDrag(surface, 345, 247, 0, -136);
            compare(panel.route, "playlist:move:1:2:0");
        }
        function test_grabOffsetAndReversal() {
            mousePress(surface, 345, 143);
            mouseMove(surface, 345, 154);
            compare(panel.route, "playlist:drag:1:0:0:125.00");
            mouseMove(surface, 345, 212);
            compare(panel.route, "playlist:drag:1:0:1:183.00");
            mouseMove(surface, 345, 160);
            compare(panel.route, "playlist:drag:1:0:0:131.00");
            mouseRelease(surface, 345, 160);
            compare(panel.route, "playlist:move:1:0:0");
        }
        function test_cancelOutside() {
            mousePress(surface, 345, 110);
            mouseMove(surface, 345, 186);
            mouseRelease(surface, 345, 309);
            compare(panel.route, "playlist:cancel-drag");
        }
        function test_resizeCancels() {
            mousePress(surface, 345, 110);
            mouseMove(surface, 345, 186);
            surface.width = 390;
            compare(panel.route, "playlist:cancel-drag");
            mouseRelease(surface, 345, 186);
            surface.width = 393;
            compare(panel.route, "playlist:cancel-drag");
        }
        function test_stale() {
            mousePress(surface, 345, 110);
            mouseMove(surface, 345, 180);
            compare(panel.route, "playlist:drag:1:0:1:184.00");
            panel.revision++;
            mouseRelease(surface, 345, 247);
            compare(panel.route, "playlist:cancel-drag");
        }
    }
}
