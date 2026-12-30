// @rhine-test qt_archive_swipe_regression ui.archive.swipe_records | 档案唱片滑动手势
import QtQuick
import QtTest
import "../../qml"

Item {
    id: surface
    width: 393
    height: 320
    property bool compactLayout: true
    property real stageScale: 1
    property bool ios: true
    function focusInputLayer() {}

    QtObject {
        id: panel
        property var state: ({mode: "archive", lyricsMode: false, commentsMode: false, archiveListY: 50, compactUnit: 1, playerBounds: {y: 290}})
        property string token: "1:list:song"
        property bool editable: true
        readonly property real extent: editable ? 110 : 60
        property real offset: 0
        property real scroll: 0
        property string route: ""
        property var hits: [
            {x: 0, y: 50, width: 393, height: 48, action: "open"},
            {x: 0, y: 98, width: 393, height: 48, action: "mobile:archive:1", swipeToken: token, swipeWidth: extent},
            {x: editable ? 283 : 333, y: 98, width: offset >= extent - 10 ? 55 : 0, height: 48,
             action: "mobile:swipe-next:" + token, swipeToken: token, swipeWidth: extent},
            {x: 338, y: 98, width: editable && offset >= 100 ? 55 : 0, height: 48,
             action: "mobile:swipe-remove:" + token, swipeToken: token, swipeWidth: extent}
        ]
        function pointer() {}
        function stopCompactFlick() { return false; }
        function flickCompactScroll() {}
        function dragCompactScroll(delta) { scroll += delta; }
        function setArchiveSwipe(key, distance) { offset = distance; }
        function action(value) {
            if (!value.startsWith("mobile:archive-")) {
                route = value;
            }
        }
    }

    TouchInput { stage: surface; backend: panel }

    TestCase {
        name: "ArchiveSwipe"
        when: windowShown
        function init() {
            panel.token = "1:list:song";
            panel.editable = true;
            panel.route = "";
            panel.scroll = 0;
        }
        function drag(x, y, dx, dy) {
            const sequence = touchEvent(surface);
            sequence.press(0, surface, x, y).commit();
            sequence.move(0, surface, x + dx, y + dy).commit();
            wait(20);
            sequence.release(0, surface, x + dx, y + dy).commit();
        }
        function openRow() {
            drag(260, 122, -120, 3);
            tryCompare(panel, "offset", 110);
            compare(panel.scroll, 0);
            compare(panel.route, "");
        }
        function test_close() {
            openRow();
            drag(120, 122, 100, 0);
            tryCompare(panel, "offset", 0);
            compare(panel.route, "");
        }
        function test_vertical() {
            openRow();
            drag(200, 122, 2, -50);
            verify(panel.scroll > 0);
            tryCompare(panel, "offset", 0);
            compare(panel.route, "");
        }
        function test_next() {
            openRow();
            mouseClick(surface, 310, 122);
            compare(panel.route, "mobile:swipe-next:" + panel.token);
            compare(panel.offset, 0);
        }
        function test_fullSwipe() {
            drag(380, 122, -350, 0);
            tryCompare(panel, "offset", 110);
            compare(panel.route, "");
            mouseClick(surface, 150, 72);
            tryCompare(panel, "offset", 0);
            compare(panel.route, "");
        }
        function test_remove() {
            openRow();
            mouseClick(surface, 365, 122);
            compare(panel.route, "mobile:swipe-remove:" + panel.token);
            compare(panel.offset, 0);
        }
        function test_refresh() {
            openRow();
            panel.token = "1:list:other";
            tryCompare(panel, "offset", 0);
        }
        function test_readonly() {
            panel.editable = false;
            drag(260, 122, -70, 2);
            tryCompare(panel, "offset", 60);
            mouseClick(surface, 365, 122);
            compare(panel.route, "mobile:swipe-next:" + panel.token);
            compare(panel.offset, 0);
        }
        function test_nonSong() {
            drag(260, 72, -120, 0);
            compare(panel.offset, 0);
            compare(panel.route, "");
        }
    }
}
