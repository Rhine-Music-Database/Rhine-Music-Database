// @rhine-test qt_panel_scroll_regression ui.panel.scroll_content | 面板滚动交互
import QtQuick
import QtTest
import QtQuick.Controls.Basic
import "../../qml"
Item {
    width: 400
    height: 400
    PanelFlickable {
        id: panel
        width: 200
        height: 400
        contentHeight: 1600
        contentWidth: width
    }
    PanelListView {
        id: list
        x: 200
        width: 200
        height: 400
        model: 100
        delegate: Item { width: 200; height: 24 }
    }
    TestCase {
        when: windowShown
        name: "SharedScroll"
        function test_drag() {
            for (const target of [panel, list]) {
                const bar = target.ScrollBar.vertical;
                verify(bar.visible);
                mouseDrag(bar, 6, 20, 0, 170);
                verify(target.contentY > 300);
                target.flick(0, -800);
                verify(target.flicking);
                const from = target.contentY;
                tryVerify(function () { return target.contentY > from; });
                target.cancelFlick();
            }
            panel.contentHeight = 100;
            tryCompare(panel.ScrollBar.vertical, "visible", false);
        }
    }
}
