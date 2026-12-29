// @rhine-test qt_playlist_name_regression ui.playlist.edit_name | 竖屏创建与重命名歌单的校验、键盘和操作
import QtQuick
import QtTest
import "../../qml"

Item {
    width: 393
    height: 852

    PlaylistNamePage {
        id: page
        width: 393
        height: 852
        dark: false
        textScale: 1
        rename: false
        originalName: ""
        maximum: 5
        busy: false
        errorMessage: ""
        discSource: Qt.resolvedUrl("../../../Assets/hud/quality-disc.png")
        keyboardInset: 330
    }

    SignalSpy {
        id: submit
        target: page
        signalName: "submitted"
    }
    SignalSpy {
        id: cancel
        target: page
        signalName: "cancelled"
    }
    SignalSpy {
        id: edits
        target: page
        signalName: "edited"
    }

    TestCase {
        name: "PlaylistName"
        when: windowShown
        readonly property var field: findChild(page, "playlistName")
        readonly property var save: findChild(page, "playlistSave")

        function init() {
            page.width = 393;
            page.height = 852;
            page.keyboardInset = 330;
            page.textScale = 1;
            page.dark = false;
            page.glass = false;
            page.nativeGlass = false;
            page.rename = false;
            page.originalName = "";
            page.busy = false;
            page.errorMessage = "";
            page.start("");
            submit.clear();
            cancel.clear();
            edits.clear();
        }

        function test_create() {
            verify(field.activeFocus);
            compare(save.text, "创建");
            field.text = "   ";
            keyClick(Qt.Key_Return);
            compare(submit.count, 0);
            field.text = "  小夜曲🎵🎵  ";
            compare(page.count, 5);
            verify(save.enabled);
            keyClick(Qt.Key_Return);
            compare(submit.count, 1);
            compare(submit.signalArguments[0][0], "小夜曲🎵🎵");
            page.busy = true;
            verify(field.readOnly);
            mouseClick(save);
            keyClick(Qt.Key_Return);
            compare(submit.count, 1);
        }

        function test_rename() {
            page.rename = true;
            page.originalName = "晚风";
            page.start(page.originalName);
            compare(field.selectedText, "晚风");
            compare(save.text, "保存");
            verify(!save.enabled);
            mouseClick(findChild(page, "playlistClear"));
            compare(field.text, "");
            verify(field.activeFocus);
            compare(edits.signalArguments[edits.count - 1][0], "");
            keyClick(Qt.Key_A);
            mouseClick(save);
            compare(submit.count, 1);
            compare(submit.signalArguments[0][0], "a");
            page.errorMessage = "名称已被使用";
            const error = findChild(page, "playlistError");
            compare(error.text, page.errorMessage);
            keyClick(Qt.Key_B);
            verify(!error.visible);
            keyClick(Qt.Key_Escape);
            compare(cancel.count, 1);
        }

        function test_glassAndDraft() {
            page.glass = true;
            page.rename = true;
            page.originalName = "原名";
            page.start("新名");
            compare(field.text, "新名");
            verify(!field.selectedText);
            verify(save.enabled);
            field.text = "  原名 ";
            verify(!save.enabled);
            keyClick(Qt.Key_Return);
            compare(submit.count, 0);
        }

        function test_nativeBar_data() {
            return [
                {
                    tag: "create",
                    rename: false,
                    action: "创建"
                },
                {
                    tag: "rename",
                    rename: true,
                    action: "保存"
                }
            ];
        }

        function test_nativeBar(data) {
            page.rename = data.rename;
            page.originalName = data.rename ? "晚风" : "";
            page.start(page.originalName);
            page.glass = true;
            waitForRendering(page);
            compare(page.glassButtons.length, 2);
            compare(page.glassButtons[1].bounds, save.mapToItem(page, Qt.rect(0, 0, save.width, save.height)));
            verify(!page.glassButtons[1].enabled);
            page.nativeGlass = true;
            verify(!save.background.visible);
            compare(save.contentItem.opacity, 0);
            field.text = "夜曲";
            verify(page.glassButtons[1].enabled);
            mousePress(save);
            verify(page.glassButtons[1].pressed);
            mouseRelease(save);
            compare(submit.count, 1);
            page.busy = true;
            compare(page.glassButtons[1].text, "处理中");
            verify(!page.glassButtons[1].enabled);
            page.busy = false;
            page.errorMessage = "请刷新资料库后重试";
            compare(page.glassButtons[1].text, data.action);
            verify(page.glassButtons[1].enabled);
            compare(field.text, "夜曲");
            verify(findChild(page, "playlistError").visible);
            page.nativeGlass = false;
            verify(save.background.visible);
            compare(save.contentItem.opacity, 1);
            page.glass = false;
            compare(page.glassButtons.length, 0);
        }

        function test_layout_data() {
            return [
                {
                    tag: "light",
                    w: 393,
                    h: 852,
                    dark: false,
                    paper: "#f1f0e7"
                },
                {
                    tag: "dark",
                    w: 768,
                    h: 1024,
                    dark: true,
                    paper: "#131c18"
                }
            ];
        }

        function test_layout(data) {
            page.width = data.w;
            page.height = data.h;
            page.dark = data.dark;
            page.rename = true;
            waitForRendering(page);
            compare(page.paper.toString(), data.paper);
            compare(page.accent.toString(), "#d5a348");
            const header = findChild(page, "playlistMasthead");
            const title = findChild(page, "playlistHeading");
            verify(header.visible && !title.truncated);
            compare(header.mapToItem(page, 0, 0).x, field.mapToItem(page, 0, 0).x);
            verify(header.mapToItem(page, 0, header.height).y < field.mapToItem(page, 0, 0).y);
            verify(field.mapToItem(page, 0, field.height).y <= page.height - page.keyboardInset);
        }

        function test_keyboardThreshold() {
            page.width = 320;
            page.height = 568;
            page.keyboardInset = 0;
            const header = findChild(page, "playlistMasthead");
            verify(waitForRendering(page));
            verify(header.visible);
            // 逐像素跨过折叠点。旧布局在 270–272 反复切换，无法完成下一帧。
            for (let inset = 268; inset <= 274; ++inset) {
                page.keyboardInset = inset;
                verify(waitForRendering(page), "keyboardInset=" + inset);
                verify(field.mapToItem(page, 0, field.height).y <= page.height - inset);
            }
            page.keyboardInset = 330;
            verify(waitForRendering(page));
            verify(!header.visible);
            page.keyboardInset = 0;
            verify(waitForRendering(page));
            verify(header.visible);
        }

        function test_smallScreen() {
            page.width = 320;
            page.height = 568;
            page.textScale = 1.5;
            page.dark = true;
            field.text = "这里是六个字";
            waitForRendering(page);
            verify(!save.enabled);
            verify(!findChild(page, "playlistMasthead").visible);
            const error = findChild(page, "playlistError");
            verify(error.visible);
            verify(error.mapToItem(page, 0, error.height).y <= page.height - page.keyboardInset);
            verify(field.mapToItem(page, 0, field.height).y <= page.height - page.keyboardInset);
            verify(field.height >= 44 && save.height >= 44);
            mouseClick(findChild(page, "playlistCancel"));
            compare(cancel.count, 1);
        }
    }
}
