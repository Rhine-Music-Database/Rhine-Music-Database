pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Flickable {
    id: list
    objectName: "studioTrackList"
    required property var workspace
    readonly property int rowHeight: workspace.narrow ? 49 : 56
    readonly property string song: workspace.session.songIdentity
    // Only the view is reordered. The mixer and the lead selector keep their original track IDs.
    property var order: ({})
    readonly property var lanes: {
        const tracks = workspace.tracks;
        const result = [];
        function siblings(parent) {
            const group = tracks.filter(t => (t.parentId || "") === parent);
            const ids = order[parent];
            if (!ids)
                return group;
            // Model switches can add or remove tracks without invalidating the other positions.
            const rank = id => ids.includes(id) ? ids.indexOf(id) : ids.length;
            return group.sort((a, b) => rank(a.id) - rank(b.id));
        }
        for (const lane of siblings("")) {
            result.push(lane);
            if ((lane.id === "piano" && workspace.pianoOpen) || (lane.id === "drums" && workspace.drumsOpen))
                result.push(...siblings(lane.id));
        }
        return result;
    }
    property string pressedId: ""
    property point origin
    property point pointer
    property bool dragging: false
    readonly property var source: pressedId ? lanes.find(t => t.id === pressedId) : null
    readonly property bool overList: dragging && pointer.x >= 0 && pointer.x < width && pointer.y >= 0 && pointer.y < height
    readonly property int insertion: {
        if (!source || !overList)
            return -1;
        const y = contentY + pointer.y;
        let index = Math.max(0, Math.min(lanes.length, Math.floor(y / rowHeight)));
        const from = lanes.indexOf(source);
        const center = (index + 0.5) * rowHeight;
        if (y > center || (index > from && y === center))
            ++index;
        if (source.parentId) {
            const first = lanes.findIndex(t => t.id === source.parentId) + 1;
            const count = lanes.filter(t => t.parentId === source.parentId).length;
            return Math.max(first, Math.min(index, first + count));
        }
        // A top-level track may never split an expanded piano or drum group.
        while (index < lanes.length && lanes[index].parentId)
            ++index;
        return index;
    }
    contentWidth: width
    contentHeight: lanes.length * rowHeight
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    onSongChanged: {
        cancelDrag();
        order = {};
    }
    onVisibleChanged: if (!visible) cancelDrag()
    onEnabledChanged: if (!enabled) cancelDrag()

    function beginDrag(id, point) {
        cancelFlick();
        pressedId = id;
        origin = point;
        pointer = point;
    }
    function moveDrag(point) {
        if (!source)
            return;
        pointer = point;
        if (!dragging && Math.hypot(point.x - origin.x, point.y - origin.y) < Qt.styleHints.startDragDistance)
            return;
        dragging = true;
        const p = mapToItem(workspace, point.x, point.y);
        // The pointer cannot cross the screen boundary in a maximized window.
        if (p.x < 4 || p.x >= workspace.width - 4 || p.y < 4 || p.y >= workspace.height - 4) {
            const lane = source;
            // A native drag can consume the release and run a nested event loop.
            cancelDrag();
            if (lane.audio && workspace.session.canExport) {
                workspace.nativeDragStarted();
                workspace.session.dragTrack(lane.id);
            }
        }
    }
    function cancelDrag() {
        dragging = false;
        pressedId = "";
    }
    function releaseDrag() {
        const click = !!source && !dragging;
        if (insertion >= 0) {
            const parent = source.parentId || "";
            const isPeer = t => (t.parentId || "") === parent && t.id !== pressedId;
            const ids = lanes.filter(isPeer).map(t => t.id);
            const at = lanes.slice(0, insertion).filter(isPeer).length;
            ids.splice(at, 0, pressedId);
            order = Object.assign({}, order, { [parent]: ids });
        }
        cancelDrag();
        return click;
    }
    Timer {
        interval: 30
        repeat: true
        running: list.overList && list.contentHeight > list.height
                 && (list.pointer.y < 25 || list.pointer.y > list.height - 25)
        onTriggered: {
            const dy = list.pointer.y < 25 ? -8 : 8;
            list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY + dy));
        }
    }
    Rectangle {
        visible: list.insertion >= 0
        z: 1
        width: list.width
        height: 3
        color: list.workspace.highlight
        y: Math.max(0, Math.min(list.insertion * list.rowHeight - 1, list.contentHeight - height))
    }
}
