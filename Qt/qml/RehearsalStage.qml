import QtQuick

// Shared by the rehearsal workspace and the independent, silent MV window.
Item {
    id: stage
    required property var session
    required property string fontName
    property bool hasVideo: false
    property bool preview: false
    readonly property var audio: session.audio
    readonly property real now: audio.positionMs
    readonly property bool hasLyrics: session.lines.length > 0
    readonly property string voiceLabel: {
        if (session.vocalState === "instrumental")
            return "纯音乐";
        if (session.vocalState === "accompaniment")
            return "伴奏版";
        if (session.vocalState === "uncertain")
            return "人声不明确";
        return "";
    }
    readonly property var notes: {
        const tracks = session.tracks;
        for (let i = 0; i < tracks.length; ++i) {
            if (tracks[i].vocal && tracks[i].id === session.leadId)
                return tracks[i].notes || [];
        }
        return [];
    }
    readonly property var line: session.lines[session.lineIndex] || null
    readonly property var nextLine: session.lines[session.lineIndex + 1] || null
    readonly property int wordIndex: {
        if (!line || !line.words || !line.words.length)
            return -1;
        const words = line.words;
        let index = -1;
        while (index + 1 < words.length && words[index + 1].startMs <= now)
            ++index;
        return index;
    }
    // The mixer resamples for slow practice, so the guide follows the audible key.
    readonly property real semitones: 12 * Math.log2(Math.max(0.5, audio.rate))
    readonly property var noteRange: {
        // Free singing has no reference notes to anchor the scale. Show the
        // entire microphone detector range, including low voices below C3.
        if (!notes.length)
            return [34, 88];
        let low = 127, high = 0;
        for (let i = 0; i < notes.length; ++i) {
            low = Math.min(low, notes[i][0]);
            high = Math.max(high, notes[i][0]);
        }
        low += semitones;
        high += semitones;
        const mid = (low + high) * 0.5;
        return [Math.min(low - 2, mid - 7), Math.max(high + 2, mid + 7)];
    }
    readonly property real target: {
        // Match the centre of the same 40 ms microphone window as the plotted trace.
        const delay = audio.playing ? (20 + audio.latencyMs) * audio.rate : 0;
        const pos = (now - delay - audio.startMs) / 1000;
        const at = firstAfter(pos);
        if (at > 0 && notes[at - 1][2] > pos)
            return notes[at - 1][0] + semitones;
        return -1;
    }
    readonly property real delta: audio.pitchMidi - target
    readonly property bool comparing: audio.mic && target >= 0 && audio.pitchMidi >= 0
    readonly property bool accurate: comparing && Math.abs(delta) <= 0.5
    readonly property color gold: "#f3c26d"
    readonly property color voice: "#78e5cf"
    readonly property real inset: Math.max(12, Math.round(width * 0.035))
    clip: true

    function firstAfter(seconds) {
        let low = 0, high = notes.length;
        while (low < high) {
            const mid = (low + high) >> 1;
            if (notes[mid][1] <= seconds)
                low = mid + 1;
            else
                high = mid;
        }
        return low;
    }
    function escapeLyric(s) {
        return String(s || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }
    function lyric() {
        if (!line)
            return nextLine ? "" : escapeLyric(session.title);
        if (wordIndex < 0)
            return escapeLyric(line.text);
        const words = line.words;
        let sung = "", rest = "";
        for (let i = 0; i < words.length; ++i) {
            if (i <= wordIndex)
                sung += words[i].text;
            else
                rest += words[i].text;
        }
        return "<font color='#f3c26d'>" + escapeLyric(sung) + "</font>" + escapeLyric(rest);
    }

    Rectangle {
        anchors.fill: parent
        color: "#151c19"
        visible: !stage.hasVideo
        Image {
            anchors.fill: parent
            source: parent.visible ? stage.session.cover : ""
            asynchronous: true
            fillMode: Image.PreserveAspectCrop
            opacity: 0.40
        }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#e20d1311"
            }
            GradientStop {
                position: 0.43
                color: "#97111715"
            }
            GradientStop {
                position: 0.57
                color: "#20111715"
            }
            GradientStop {
                position: 1
                color: "#e20d1311"
            }
        }
    }
    Text {
        id: legend
        objectName: "rehearsalLegend"
        x: stage.inset
        y: Math.max(5, Math.min(22, stage.height * 0.025))
        width: parent.width - 2 * x - 80
        font.family: stage.fontName
        font.pixelSize: Math.max(11, Math.min(16, stage.height * 0.028))
        color: "#e8ebdf"
        elide: Text.ElideRight
        text: {
            const prefix = stage.voiceLabel ? stage.voiceLabel + "  /  " : "";
            if (!stage.notes.length)
                return prefix + (stage.audio.mic ? "自由哼唱  /  我的音高" : "自由哼唱  /  开启麦克风查看音高");
            if (!stage.audio.mic)
                return prefix + "目标旋律  /  开启麦克风可对照音高";
            return prefix + "目标旋律  /  我的音高";
        }
    }
    Text {
        objectName: "rehearsalIntonation"
        anchors.right: parent.right
        anchors.rightMargin: stage.inset
        y: legend.y
        font.family: stage.fontName
        font.pixelSize: legend.font.pixelSize
        font.weight: Font.DemiBold
        color: stage.accurate ? stage.voice : stage.gold
        text: !stage.comparing ? "" : stage.accurate ? "音准 ✓" : stage.delta > 0 ? "偏高 ↓" : "偏低 ↑"
    }
    // Coalesce microphone and transport updates. When the MV window has
    // the main stage, keep the embedded preview at a lower refresh rate.
    Timer {
        id: repaint
        objectName: "pitchRefresh"
        interval: stage.preview ? 100 : 33
        onTriggered: if (stage.visible) pitch.requestPaint()
    }
    function schedulePitch() {
        if (visible && !repaint.running)
            repaint.start();
    }
    Connections {
        target: stage.session
        enabled: stage.visible
        function onTraceChanged() { stage.schedulePitch(); }
    }
    Canvas {
        id: pitch
        anchors.left: parent.left
        anchors.leftMargin: stage.inset
        anchors.right: parent.right
        anchors.rightMargin: stage.inset
        anchors.top: legend.bottom
        anchors.topMargin: 4
        height: parent.height * (stage.hasLyrics ? 0.34 : 0.5)
        onWidthChanged: stage.schedulePitch()
        onHeightChanged: stage.schedulePitch()
        onVisibleChanged: stage.schedulePitch()
        onPaint: {
            if (height <= 0 || width <= 40)
                return;
            const ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            const [low, high] = stage.noteRange;
            const step = (height - 8) / (high - low);
            const readHead = 28 + 0.33 * (width - 28);
            const scale = (width - 28) / (width < 730 ? 5000 : 8000);
            const firstMs = stage.now - (readHead - 28) / scale;
            const xAt = ms => readHead + (ms - stage.now) * scale;
            const yAt = midi => 4 + (high - midi) * step;
            ctx.font = "11px sans-serif";
            for (let key = Math.ceil(low); key <= high; ++key) {
                const y = Math.round(yAt(key));
                const isC = key % 12 === 0;
                ctx.fillStyle = isC ? "#b0bcb5" : "#25ddeddf";
                if (isC && (step * 12 >= 12 || key % 24 === 0))
                    ctx.fillText("C" + (key / 12 - 1), 0, y + 4);
                ctx.fillRect(28, y, width - 28, isC ? 1.1 : 0.6);
            }
            ctx.save();
            ctx.beginPath();
            ctx.rect(28, 0, width - 28, height);
            ctx.clip();
            const first = Math.max(0, stage.firstAfter((firstMs - stage.audio.startMs) / 1000) - 1);
            const bar = Math.max(3, Math.min(11, step * 0.86));
            for (let i = first; i < stage.notes.length; ++i) {
                const [key, from, to] = stage.notes[i];
                const a = xAt(stage.audio.startMs + from * 1000);
                if (a > width)
                    break;
                const b = xAt(stage.audio.startMs + to * 1000);
                ctx.fillStyle = b < readHead ? "#869491" : "#f1f3e9";
                ctx.fillRect(a, yAt(key + stage.semitones) - bar * 0.5, Math.max(1.5, b - a - 1), bar);
            }
            ctx.fillStyle = stage.gold;
            ctx.fillRect(readHead - 0.9, 0, 1.8, height);
            // Keep gaps on rests or lost microphone samples. The trace is
            // already offset to song time by the capture controller.
            ctx.lineWidth = Math.max(2, Math.min(4, bar * 0.5));
            ctx.lineJoin = "round";
            ctx.strokeStyle = stage.voice;
            ctx.beginPath();
            let previous = -Infinity;
            const trace = stage.session.trace;
            let lo = 0, hi = trace.length;
            while (lo < hi) {
                const mid = (lo + hi) >> 1;
                if (trace[mid][0] < firstMs)
                    lo = mid + 1;
                else
                    hi = mid;
            }
            for (let i = lo; i < trace.length; ++i) {
                const [time, midi] = trace[i];
                if (time > stage.now + 60)
                    break;
                if (midi < 0) {
                    previous = -Infinity;
                    continue;
                }
                const x = xAt(time), y = yAt(midi);
                if (time - previous > 130 || time < previous)
                    ctx.moveTo(x, y);
                else
                    ctx.lineTo(x, y);
                previous = time;
            }
            ctx.stroke();
            ctx.restore();
        }
    }
    onNowChanged: schedulePitch()
    onNotesChanged: schedulePitch()
    onSemitonesChanged: schedulePitch()
    Column {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Math.max(8, stage.height * 0.06)
        x: stage.inset
        width: Math.max(1, parent.width - 2 * x)
        spacing: 3
        Text {
            width: parent.width
            text: stage.lyric()
            textFormat: Text.StyledText
            color: "#ffffff"
            font.family: stage.fontName
            font.pixelSize: Math.max(18, Math.min(68, stage.height * 0.092, stage.width * 0.052))
            font.weight: Font.DemiBold
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 15
            maximumLineCount: 2
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            style: Text.Outline
            styleColor: "#66000000"
        }
        Text {
            objectName: "rehearsalNextLyric"
            width: parent.width
            text: stage.hasLyrics ? (stage.nextLine ? stage.nextLine.text : "") : "暂无同步歌词 · 可设置 A/B 循环"
            textFormat: Text.PlainText
            color: "#d0d7d0"
            font.family: stage.fontName
            font.pixelSize: Math.max(13, Math.min(36, stage.height * 0.051))
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 12
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
        }
    }
}
