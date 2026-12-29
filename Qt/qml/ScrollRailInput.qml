import QtQuick

// 只接管轨道上的完整按压序列。其它按压继续交给下层列表、复制按钮或场景。
MouseArea {
    id: rail
    required property var backend
    required property real stageScale
    anchors.fill: parent
    preventStealing: true
    acceptedButtons: Qt.LeftButton
    enabled: !backend.state.closing && !backend.state.viewer && stageScale > 0
    property bool dragging: false
    readonly property string scope: [backend.state.modal, backend.state.mode, backend.state.lyricsMode,
        backend.state.commentsMode, width, height].join(":")

    function cancelDrag() {
        if (dragging) {
            dragging = false;
            backend.railPointer("pointercancel", 0, 0);
        }
    }

    onPressed: function (mouse) {
        dragging = backend.railPointer("pointerdown", mouse.x / stageScale, mouse.y / stageScale);
        mouse.accepted = dragging;
    }
    onPositionChanged: function (mouse) {
        if (dragging)
            backend.railPointer("pointermove", mouse.x / stageScale, mouse.y / stageScale);
    }
    onReleased: function (mouse) {
        if (dragging) {
            dragging = false;
            backend.railPointer("pointerup", mouse.x / stageScale, mouse.y / stageScale);
        }
    }
    onCanceled: cancelDrag()
    onScopeChanged: cancelDrag()
    onEnabledChanged: {
        if (!enabled)
            cancelDrag();
    }
}
