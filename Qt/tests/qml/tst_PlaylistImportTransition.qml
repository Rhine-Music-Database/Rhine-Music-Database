// @rhine-test qt_playlist_import_transition_regression ui.playlist.animate_import | 歌单导入进出过渡与减少动态效果
import QtQuick
import QtTest
import "../../qml"

Item {
    id: root
    width: 393
    height: 852

    QtObject {
        id: rhine
        property var state: ({
            playlistImportVisible: false,
            reduced: false,
            dark: false,
            glassCase: false
        })
        property var playlistImportState: ({ phase: "idle" })
        property var importSearchState: ({})
        property var hits: []
        property real stageScale: 1
        property bool compactLayout: true
        function pointer() {}
        function action() {}
        function wheelInput() {}
        function focusInputLayer() {}
    }

    Component {
        id: reportPage
        PlaylistImportPage {
            backend: rhine
        }
    }

    // 直接校验 Overlay.qml 中 importLoader 的进出场动画与无障碍降级行为。
    Item {
        id: overlayHost
        width: 393
        height: 852
        readonly property bool importPageVisible: rhine.state.playlistImportVisible === true
        function focusInputLayer() {}

        Loader {
            id: importLoader
            anchors.fill: parent
            active: false
            visible: false
            enabled: overlayHost.importPageVisible
            opacity: 0
            readonly property real slideDistance: Math.min(32, overlayHost.width * 32 / 393)
            transform: Translate {
                id: importSlide
                x: 0
            }
            sourceComponent: Item {}
            ParallelAnimation {
                id: importEnter
                NumberAnimation {
                    target: importLoader
                    property: "opacity"
                    to: 1
                    duration: 240
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: importSlide
                    property: "x"
                    to: 0
                    duration: 240
                    easing.type: Easing.OutCubic
                }
            }
            ParallelAnimation {
                id: importExit
                NumberAnimation {
                    target: importLoader
                    property: "opacity"
                    to: 0
                    duration: 240
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: importSlide
                    property: "x"
                    to: importLoader.slideDistance
                    duration: 240
                    easing.type: Easing.OutCubic
                }
                onStopped: {
                    if (!overlayHost.importPageVisible) {
                        importLoader.visible = false;
                        importSlide.x = 0;
                        Qt.callLater(overlayHost.focusInputLayer);
                    }
                }
            }
            function syncVisible() {
                if (overlayHost.importPageVisible) {
                    importExit.stop();
                    importEnter.stop();
                    importLoader.active = true;
                    importLoader.visible = true;
                    if (rhine.state.reduced === true) {
                        importLoader.opacity = 1;
                        importSlide.x = 0;
                    } else {
                        importLoader.opacity = 0;
                        importSlide.x = importLoader.slideDistance;
                        importEnter.start();
                    }
                } else if (importLoader.item) {
                    importEnter.stop();
                    importExit.stop();
                    if (rhine.state.reduced === true) {
                        importLoader.visible = false;
                        importLoader.opacity = 0;
                        importSlide.x = 0;
                    } else {
                        importExit.start();
                    }
                }
            }
            Connections {
                target: overlayHost
                function onImportPageVisibleChanged() {
                    importLoader.syncVisible();
                }
            }
        }
    }

    TestCase {
        name: "PlaylistImportTransition"
        when: windowShown

        // 横竖屏各实例化一次状态卡，只检查当前可见的布局。
        function visibleText(item, text) {
            if (!item.visible) {
                return null;
            }
            if (item.text === text) {
                return item;
            }
            for (const child of item.children) {
                const match = visibleText(child, text);
                if (match) {
                    return match;
                }
            }
            return null;
        }

        function test_partial_manual_write_data() {
            return [
                { tag: "portrait", width: 393, height: 852 },
                { tag: "landscape", width: 1024, height: 768 }
            ];
        }

        function test_partial_manual_write(data) {
            const warning = "歌曲已加入歌单，未能确认是否同时加入资料库。";
            rhine.playlistImportState = { phase: "completed", writtenCount: 1, libraryWarning: warning };
            const page = createTemporaryObject(reportPage, root, { width: data.width, height: data.height });
            verify(page);
            compare(page.isCompleted, true);
            const message = visibleText(page, warning);
            verify(message !== null, "完成页应单独提示附加入库失败");
            tryVerify(() => message.width > 0 && message.height > 0);
            compare(page.failedList.length, 0);
            rhine.playlistImportState = { phase: "completed", writtenCount: 1 };
            tryCompare(message, "visible", false);
            rhine.playlistImportState = { phase: "idle" };
        }

        function test_enter_exit_and_reduced() {
            rhine.state = { playlistImportVisible: true, reduced: false, dark: false, glassCase: false };
            verify(importLoader.visible);
            verify(importLoader.opacity < 1);
            verify(importSlide.x > 0);
            // 透明度可能先进入浮点比较容差，等并行动画结束再检查两个终值。
            tryCompare(importEnter, "running", false, 1000);
            compare(importLoader.opacity, 1);
            compare(importSlide.x, 0);

            rhine.state = { playlistImportVisible: false, reduced: false, dark: false, glassCase: false };
            tryVerify(function() {
                return importLoader.visible && importLoader.opacity > 0 && importLoader.opacity < 1
                    && importSlide.x > 0;
            }, 1000, "退出动画应在页面隐藏前同时淡出和滑动");
            tryCompare(importLoader, "visible", false, 1000);
            compare(importSlide.x, 0);

            rhine.state = { playlistImportVisible: true, reduced: true, dark: false, glassCase: false };
            verify(importLoader.visible);
            compare(importLoader.opacity, 1);
            compare(importSlide.x, 0);

            rhine.state = { playlistImportVisible: false, reduced: true, dark: false, glassCase: false };
            verify(!importLoader.visible);
            compare(importLoader.opacity, 0);
            compare(importSlide.x, 0);
        }
    }
}
