pragma ComponentBehavior: Bound
import QtQuick

// The ruler and every track share absolute song coordinates. Notes and chords
// are relative to the excerpt. The playhead moves without repainting the score.
Item {
    id: graph
    required property var workspace
    property var lane: null
    property bool chordLane: false
    readonly property var notes: lane ? lane.notes || [] : []
    readonly property var chords: chordLane ? (workspace.session.chords || []) : []
    readonly property var currentChord: chords.length ? chordAt(workspace.audio.positionMs - origin) : null
    readonly property string currentLabel: currentChord && currentChord.label !== "N.C." ? currentChord.label : ""
    readonly property real start: workspace.zoomed ? workspace.zoomStart : workspace.audio.startMs
    readonly property real end: workspace.zoomed ? workspace.zoomEnd : workspace.endMs
    readonly property real span: Math.max(1, end - start)
    readonly property real origin: workspace.audio.startMs
    readonly property color ink: workspace.ink
    readonly property color line: workspace.line
    readonly property color muted: workspace.muted
    readonly property color noteColor: lane && lane.vocal ? (workspace.dark ? "#90d8cd" : "#286555") : ink
    clip: true
    function xAt(ms) {
        return width * (ms - start) / span;
    }
    function timeAt(x) {
        return start + Math.max(0, Math.min(1, x / Math.max(1, width))) * span;
    }
    // Zoom the shared time axis about the pointer. Seeking and A/B editing
    // remain independent, including when the audio starts after t = 0.
    function zoomAt(x, steps) {
        const total = workspace.audio.durationMs;
        if (total <= 0 || width <= 0 || !steps)
            return;
        const next = Math.max(Math.min(500, total), span * Math.pow(1.25, -steps));
        if (next >= total - .001) {
            workspace.zoomEnd = 0;
            return;
        }
        const ratio = Math.max(0, Math.min(1, x / width));
        const left = Math.max(origin, Math.min(workspace.endMs - next, timeAt(x) - ratio * next));
        workspace.zoomStart = left;
        workspace.zoomEnd = left + next;
    }
    function chordAt(ms) {
        // Intervals are sorted, half-open and may contain gaps.
        let lo = 0, hi = chords.length;
        while (lo < hi) {
            const mid = (lo + hi) >> 1;
            if (chords[mid].startMs <= ms)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo > 0 && ms < chords[lo - 1].endMs ? chords[lo - 1] : null;
    }
    FontMetrics {
        id: chordFont
        font.family: graph.workspace.fontName
        font.pixelSize: Math.max(12, graph.workspace.size - 1)
        font.weight: Font.DemiBold
    }
    // Keep the bar ticks even when a whole song fits in a few hundred pixels.
    // Label only the boundaries with room, including a bar cut by the zoom.
    readonly property var chordMarkers: {
        const labels = [];
        let right = 0;
        for (const chord of chords) {
            if (origin + chord.startMs >= end)
                break;
            if (origin + chord.endMs <= start || !chord.label || chord.label === "N.C.")
                continue;
            const left = Math.max(0, Math.round(xAt(origin + chord.startMs))) + 4;
            if (left < right)
                continue;
            const length = Math.ceil(chordFont.advanceWidth(chord.label));
            if (left + length <= width) {
                labels.push({left: left, length: length, label: chord.label, startMs: chord.startMs});
                right = left + length + 8;
            }
        }
        return labels;
    }
    onStartChanged: grid.requestPaint()
    onEndChanged: grid.requestPaint()
    onOriginChanged: grid.requestPaint()
    onNotesChanged: grid.requestPaint()
    onChordsChanged: grid.requestPaint()
    onLineChanged: grid.requestPaint()
    onNoteColorChanged: grid.requestPaint()

    Rectangle {
        visible: graph.chordLane
        anchors.fill: parent
        color: graph.workspace.bar
    }
    Rectangle {
        visible: !!graph.currentLabel
        x: graph.currentChord ? graph.xAt(graph.origin + graph.currentChord.startMs) : 0
        width: graph.currentChord ? Math.max(1, graph.xAt(graph.origin + graph.currentChord.endMs) - x) : 0
        height: parent.height
        color: graph.workspace.highlight
        opacity: 0.32
    }
    Rectangle {
        x: graph.xAt(graph.workspace.session.aMs)
        width: Math.max(0, graph.xAt(graph.workspace.session.bMs) - x)
        height: parent.height
        color: graph.workspace.highlight
        opacity: graph.workspace.session.looping ? 0.20 : 0.10
        visible: graph.workspace.selected
    }
    Canvas {
        id: grid
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: if (visible)
            requestPaint()
        onPaint: {
            if (width <= 0 || height <= 0)
                return;
            const ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            if (graph.chordLane) {
                ctx.fillStyle = graph.muted;
                let lastTick = -3, bar = -1;
                for (const chord of graph.chords) {
                    const x = Math.round(graph.xAt(graph.origin + chord.startMs));
                    if (x >= width)
                        break;
                    if (x >= 0 && x - lastTick >= 3) {
                        const tick = chord.bar === bar ? 3 : 6;
                        ctx.fillRect(x, height - tick, 1, tick);
                        lastTick = x;
                    }
                    bar = chord.bar;
                }
                return;
            }
            const interval = graph.span * 64 / width;
            const scale = Math.pow(10, Math.floor(Math.log10(interval)));
            const step = scale * (interval <= scale * 2 ? 2 : (interval <= scale * 5 ? 5 : 10));
            ctx.fillStyle = graph.line;
            for (let t = Math.ceil(graph.start / step) * step; t <= graph.end; t += step) {
                const x = Math.round(graph.xAt(t));
                ctx.fillRect(x, 0, 1, height);
                if (!graph.lane) {
                    ctx.font = "12px sans-serif";
                    ctx.fillStyle = graph.muted;
                    ctx.fillText(graph.workspace.clock(t, step < 1000), x + 5, height - 7);
                    ctx.fillStyle = graph.line;
                }
            }
            const notes = graph.notes;
            if (!notes.length)
                return;
            let minKey = 127, maxKey = 0;
            for (let i = 0; i < notes.length; ++i) {
                minKey = Math.min(minKey, notes[i][0]);
                maxKey = Math.max(maxKey, notes[i][0]);
            }
            const range = Math.max(6, maxKey - minKey);
            ctx.fillStyle = graph.noteColor;
            for (let i = 0; i < notes.length; ++i) {
                const [pitch, from, to, velocity] = notes[i];
                const a = graph.xAt(graph.origin + 1000 * from);
                const b = graph.xAt(graph.origin + 1000 * to);
                if (b < 0 || a > width)
                    continue;
                const y = height / 2 - (pitch - (maxKey + minKey) / 2) * (height - 14) / range;
                ctx.globalAlpha = Math.min(1, 0.48 + velocity / 165);
                ctx.fillRect(a, Math.round(y) - 1, Math.max(1.5, b - a - 0.6), 3);
            }
            ctx.globalAlpha = 1;
        }
    }
    Repeater {
        model: graph.chordMarkers
        delegate: Text {
            required property var modelData
            x: modelData.left
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -2
            text: modelData.label
            textFormat: Text.PlainText
            color: graph.currentChord?.startMs === modelData.startMs ? graph.workspace.accent : graph.ink
            font: chordFont.font
        }
    }
    Text {
        visible: graph.lane !== null && !graph.notes.length
        anchors.centerIn: parent
        text: "仅音频"
        color: graph.muted
        font.family: graph.workspace.fontName
        font.pixelSize: 12
    }
    Rectangle {
        x: Math.round(graph.xAt(graph.workspace.audio.positionMs))
        width: 2
        height: parent.height
        color: graph.workspace.highlight
    }
    Rectangle {
        visible: selectArea.pressed
        x: Math.min(selectArea.initialX, selectArea.mouseX)
        width: Math.abs(selectArea.initialX - selectArea.mouseX)
        height: parent.height
        color: graph.workspace.highlight
        opacity: 0.35
    }
    MouseArea {
        id: selectArea
        property real initialX: 0
        anchors.fill: parent
        cursorShape: Qt.CrossCursor
        preventStealing: true
        onWheel: wheel => {
            const delta = wheel.pixelDelta.y ? wheel.pixelDelta.y / 60 : wheel.angleDelta.y / 120;
            if (delta)
                graph.zoomAt(wheel.x, delta);
            wheel.accepted = true;
        }
        onPressed: mouse => initialX = mouse.x
        onReleased: mouse => {
            const a = graph.timeAt(initialX);
            const b = graph.timeAt(mouse.x);
            if (Math.abs(initialX - mouse.x) < 4) {
                graph.workspace.audio.seek(b);
            } else {
                graph.workspace.session.selection(Math.min(a, b), Math.max(a, b), true);
                graph.workspace.audio.seek(Math.min(a, b));
            }
        }
    }
}
