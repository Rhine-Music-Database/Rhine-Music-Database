// @rhine-test qt_rehearsal_controls rehearsal.controls.interact_with_tracks REHEARSAL | 排练室音轨控件交互
import QtQuick
import QtTest
import "../qml" as Player

// Run with qmltestrunner -input Qt/tests/tst_Rehearsal.qml -platform offscreen.
// No network, sound devices or companion process are needed for these interactions.
Item {
    id: screen
    width: 1000
    height: 640

    QtObject {
        id: model
        property QtObject engine: QtObject {
            property bool installed: true
            property bool approvalRequired: false
            property bool installing: false
            property string status: ""
            property var download: ({})
            function install() { approvalRequired = false; installing = true; }
            function decline() { approvalRequired = false; }
            function openModelTerms(id) { model.action = ["terms", id]; }
            function showModels() { model.action = ["models"]; }
            function showCache() { model.action = ["cache"]; }
        }
        property bool canExport: true
        property bool termsAccepted: true
        property bool busy: false
        property bool ready: false
        property string modelId: "demucs"
        property string cachedModel: ""
        property string backendLabel: ""
        property var analysisOptions: ({})
        property string queueMix: "off"
        property bool shuffle: false
        property bool queueBusy: false
        property bool queuePlaying: false
        property bool queueWaiting: false
        property real queuePositionMs: 15000
        property real queueDurationMs: 185000
        property bool queueFailed: false
        property string queueStatus: ""
        property real queueProgress: 0
        property bool connected: false
        property bool karaoke: false
        property bool stage: false
        property bool guide: false
        property bool harmony: true
        property bool original: false
        property bool band: true
        property bool looping: false
        property string title: "本地测试歌曲"
        property string songIdentity: "song-one"
        property string cover: ""
        property string status: ""
        property string leadId: "voice_1"
        property string vocalState: "vocals"
        property real progress: 0
        property real bpm: 120
        property real aMs: 5000
        property real bMs: 25000
        property real beat0Ms: 0
        property var chords: []
        property int lineIndex: 0
        property var trace: [[10900, 60], [10920, 60.2]]
        property var lines: timedLines
        readonly property var timedLines: [
            {
                text: "第一行",
                startMs: 5000,
                endMs: 15000,
                words: [
                    {
                        text: "第一行",
                        startMs: 5000
                    }
                ]
            }
        ]
        property var tracks: voiceTracks
        readonly property var voiceTracks: [
            {
                id: "voice_1",
                label: "人声 1",
                vocal: true,
                audio: true,
                midi: true,
                gain: 0.7,
                notes: [[60, 4, 7, 89]]
            }
        ]
        property var options: null
        property var action: []
        property QtObject audio: QtObject {
            id: sound
            property bool mic: false
            property bool monitor: false
            property bool playing: false
            property bool calibrating: false
            property string error: ""
            property real rate: 1
            property real volume: 1
            property real latencyMs: 0
            property real monitorVolume: 0.5
            property real startMs: 5000
            property real durationMs: 20000
            property real positionMs: 11000
            property real pitchMidi: 60
            property real micLevel: 0.2
            property var inputs: ["Microphone"]
            property var outputs: ["Headphones"]
            property int inputIndex: 0
            property int outputIndex: 0
            function seek(ms) {
                positionMs = ms;
            }
        }
        function analyze(request) {
            options = request;
        }
        function dragTrack(id) {
            action = ["drag", id];
        }
        function selectModel(id, request) {
            action = ["select", id, request];
            modelId = id;
            ready = cachedModel === id;
        }
        function track(id, operation, value) {
            action = [id, operation, value];
            if (operation === "lead") {
                leadId = id;
                vocalState = "vocals";
            }
        }
        function selection(a, b, loop) {
            aMs = a;
            bMs = b;
            looping = loop;
        }
        function toggle() {
            sound.playing = !sound.playing;
        }
        function close() {
            action = ["close"];
        }
        function retryQueue() {
            action = ["retry"];
        }
        function toggleQueuePlayback() {
            queuePlaying = !queuePlaying;
        }
        function nextQueueTrack() {
            action = ["next"];
        }
    }
    Player.Rehearsal {
        id: pane
        session: model
        host: screen.Window.window
        compact: width < height
        fontName: "sans-serif"
        width: parent.width
        height: parent.height
        dark: false
        glass: false
        textScale: 1
        chromeHeight: 32
        barHeight: 60
    }
    Player.RehearsalStage {
        id: stage
        session: model
        fontName: "sans-serif"
        visible: false
    }
    TestCase {
        name: "Rehearsal"
        when: windowShown
        function button(name) {
            const target = findChild(pane, name);
            verify(!!target, name);
            tryCompare(target, "visible", true);
            return target;
        }
        function init() {
            pane.glass = false;
            pane.dark = false;
            model.engine.download = {};
            model.engine.installed = true;
            model.engine.installing = false;
            model.engine.approvalRequired = false;
            pane.devices = false;
            pane.motionEnabled = false;
            pane.closing = false;
            model.canExport = true;
            model.termsAccepted = true;
            pane.advanced = false;
            model.action = [];
            model.busy = false;
            model.stage = false;
            model.songIdentity = "song-one";
            model.modelId = "demucs";
            model.cachedModel = "";
            model.backendLabel = "";
            model.analysisOptions = {mode: "mix"};
            model.options = null;
            model.chords = [];
            pane.zoomEnd = 0;
            pane.textScale = 1;
            pane.restoreAnalysisOptions();
            model.queueMix = "off";
            model.queueWaiting = false;
            model.queueBusy = false;
            model.queuePlaying = false;
            model.queueFailed = false;
            model.queueStatus = "";
            model.queueProgress = 0;
            model.shuffle = false;
            model.ready = true;
            model.karaoke = false;
            model.leadId = "voice_1";
            model.vocalState = "vocals";
            model.lines = model.timedLines;
            model.lineIndex = 0;
            model.tracks = model.voiceTracks;
            pane.pianoOpen = false;
            pane.drumsOpen = false;
            const rows = findChild(pane, "studioTrackList");
            rows.order = {};
            rows.contentY = 0;
            model.guide = false;
            model.selection(5000, 25000, false);
            sound.mic = false;
            sound.playing = false;
            sound.positionMs = 11000;
            sound.rate = 1;
            sound.latencyMs = 0;
            sound.pitchMidi = 60;
            pane.width = screen.width;
            waitForRendering(pane);
        }
        function test_localAnalysisWithoutPet() {
            model.ready = false;
            model.connected = false;
            model.engine.installed = false;
            verify(button("installLocalAnalysis").visible);
            model.engine.approvalRequired = true;
            verify(!findChild(pane, "startAnalysis").visible);
            mouseClick(button("declineLocalAnalysis"));
            verify(!model.engine.approvalRequired);
            model.engine.approvalRequired = true;
            mouseClick(button("confirmLocalAnalysis"));
            verify(model.engine.installing);
            verify(!model.engine.approvalRequired);
        }
        function test_downloadProgress() {
            model.ready = false;
            model.engine.installed = false;
            // Standalone installation can begin without an analysis job.
            model.engine.installing = true;
            model.engine.download = {received: 47000, total: -1, speed: "12.5 KB/s", eta: "预计剩余 --:--"};
            const bar = button("rehearsalProgress");
            compare(button("downloadBytes").text, "47.0 KB 已下载");
            compare(button("downloadSpeed").text, "12.5 KB/s");
            compare(button("downloadEta").text, "预计剩余 --:--");
            verify(!findChild(pane, "queuePercent").visible);
            model.engine.download = {};
            verify(!findChild(pane, "downloadSpeed").visible);
            verify(bar.visible);
            model.engine.installed = true;
            model.engine.installing = false;
            model.busy = true;
            model.progress = 0.12;
            model.engine.download = {received: 88000000, total: 352000000, speed: "2.0 MB/s", eta: "预计剩余 02:12"};
            compare(bar.fraction, 0.25);
            compare(button("queuePercent").text, "25%");
            compare(button("downloadBytes").text, "88.0 MB / 352.0 MB");
            compare(button("downloadSpeed").text, "2.0 MB/s");
            compare(button("downloadEta").text, "预计剩余 02:12");
            pane.textScale = 1.25;
            waitForRendering(pane);
            for (const name of ["downloadSpeed", "downloadBytes", "downloadEta"])
                verify(!button(name).truncated, name);
            model.engine.download = {received: 88000000, total: 352000000, speed: "0 B/s", eta: "预计剩余 --:--"};
            compare(button("downloadSpeed").text, "0 B/s");
            compare(button("downloadEta").text, "预计剩余 --:--");
            model.engine.download = {received: 0, total: 352000000, speed: "测速中…", eta: "预计剩余 --:--"};
            compare(bar.fraction, 0);
            compare(button("downloadSpeed").text, "测速中…");
            model.engine.download = {};
            compare(bar.fraction, model.progress);
            verify(!findChild(pane, "downloadEta").visible);
        }
        function test_analysis() {
            model.ready = false;
            mouseClick(button("startAnalysis"));
            compare(model.options.mode, "mix");
            compare(model.options.strings, false);
            compare(model.options.voices, 4);
            compare(model.options.sensitivity, 0.5);
            compare(model.options.device, "auto");
            const device = findChild(pane, "rehearsalDevice");
            compare(device.count, Qt.platform.os === "windows" ? 3 : 2);
            compare(device.textAt(1), "CPU");
            device.currentIndex = 1;
            mouseClick(button("startAnalysis"));
            compare(model.options.device, "cpu");
            if (Qt.platform.os === "windows") {
                compare(device.textAt(2), "DirectML");
                device.currentIndex = 2;
                mouseClick(button("startAnalysis"));
                compare(model.options.device, "dml");
            }
        }
        function test_modelComparison() {
            model.backendLabel = "DirectML";
            verify(button("resultDemucs").selected);
            compare(button("resultBackend").text, "DirectML");
            mouseClick(button("resultRoformer"));
            compare(model.modelId, "roformer");
            verify(model.action[2] === undefined);
            verify(!model.ready);
            verify(model.options === null);
            verify(button("analysisRoformer").selected);
            model.busy = true;
            verify(!button("analysisDemucs").enabled);
            verify(!button("analysisRoformer").enabled);
            model.busy = false;
            model.cachedModel = "demucs";
            mouseClick(button("analysisDemucs"));
            verify(model.ready);
            compare(model.action[2].mode, "mix");
            verify(button("resultDemucs").selected);
            mouseClick(button("rehearsalKaraoke"));
            verify(button("karaokeDemucs").selected);
            model.cachedModel = "roformer";
            mouseClick(button("karaokeRoformer"));
            verify(model.ready);
            verify(button("karaokeRoformer").selected);
            verify(!pane.editing);
        }
        function test_incompleteNumbers() {
            model.ready = false;
            verify(!findChild(pane, "rehearsalRange"));
            verify(!findChild(pane, "rehearsalSourceMode"));
            pane.advanced = true;
            for (const field of ["Bpm", "BeatAt"])
                button("rehearsal" + field).text = ".";
            mouseClick(button("startAnalysis"));
            compare(model.options.start, 0);
            compare(model.options.duration, 0);
            compare(model.options.bpm, 0);
            compare(model.options.beat, -1);
            button("rehearsalBeatAt").text = "0";
            compare(pane.analysisOptions().beat, 0);
            compare(pane.analysisOptions().path, "");
        }
        function test_resetFormOnSongAndOptionsChange() {
            model.ready = false;
            pane.advanced = true;
            button("rehearsalBpm").text = "113";
            model.progress = 0.5;
            model.analysisOptions = {mode: "mix"};
            compare(pane.analysisOptions().bpm, 113);
            model.queueMix = "vocals";
            model.songIdentity = "another-track-with-the-same-title";
            model.queueMix = "off";
            model.analysisOptions = {mode: "stems", path: "file:///folder", voices: 2};
            compare(pane.analysisOptions().path, "");
            compare(pane.analysisOptions().mode, "mix");
            compare(pane.analysisOptions().bpm, 0);
            compare(pane.analysisOptions().voices, 2);
            model.analysisOptions = {};
            compare(pane.analysisOptions().mode, "mix");
            compare(pane.analysisOptions().voices, 4);
        }
        function test_compactEscapeClosesDespiteHiddenPanels() {
            model.ready = false;
            model.engine.approvalRequired = true;
            pane.width = pane.height - 1;
            pane.forceActiveFocus();
            keyClick(Qt.Key_Escape);
            compare(model.action, ["close"]);
            verify(model.engine.approvalRequired);
        }
        function test_stagePreviewAndChangingVocalList() {
            mouseClick(button("rehearsalKaraoke"));
            const live = button("rehearsalStage");
            const timer = findChild(live, "pitchRefresh");
            compare(timer.interval, 33);
            model.stage = true;
            compare(timer.interval, 100);
            const voice = button("rehearsalVoice");
            model.tracks = [];
            compare(voice.displayText, "自由哼唱");
            voice.activated(0);
            compare(model.action, []);
            model.stage = false;
            compare(timer.interval, 33);
        }
        function test_narrowModelLabels() {
            pane.width = pane.height;
            pane.textScale = 1.25;
            for (const prefix of ["result", "karaoke", "analysis"]) {
                model.karaoke = prefix === "karaoke";
                model.ready = prefix !== "analysis";
                waitForRendering(pane);
                const quick = button(prefix + "Demucs");
                const quality = button(prefix + "Roformer");
                verify(quick.text.includes("HTDemucs") && quick.text.includes("速度优先"));
                verify(quality.text.includes("BS-RoFormer-SW") && quality.text.includes("质量优先"));
                for (const control of [quick, quality]) {
                    const left = control.mapToItem(pane, 0, 0).x;
                    const right = control.mapToItem(pane, control.width, 0).x;
                    verify(left >= 0 && right <= pane.width);
                    verify(!control.contentItem.truncated);
                    verify(control.contentItem.contentHeight <= control.height);
                }
            }
        }
        function test_chordTimeline() {
            verify(!findChild(pane, "rehearsalChords").visible);
            model.chords = [
                {startMs: 0, endMs: 500, label: "Am", bar: 0, confidence: 0.81},
                {startMs: 500, endMs: 4000, label: "F", bar: 1, confidence: 0.76},
                {startMs: 4000, endMs: 6500, label: "N.C.", bar: 2, confidence: 0},
                {startMs: 8500, endMs: 12500, label: "Cmaj7", bar: 3, confidence: 0.85},
                {startMs: 12500, endMs: 16500, label: "G", bar: 4, confidence: 0.67}
            ];
            waitForRendering(pane);
            const line = button("rehearsalChords");
            const label = button("rehearsalCurrentChord");
            const bar = button("rehearsalChordBar");
            compare(line.width, button("rehearsalRuler").width);
            sound.seek(5000);
            compare(label.text, "Am");
            compare(bar.text, "弱起");
            sound.seek(5500);
            compare(label.text, "F");
            compare(bar.text, "第 1 小节");
            sound.seek(11000);
            compare(label.text, "—");
            compare(line.currentLabel, "");
            sound.seek(12500);
            compare(line.currentChord, null);
            compare(bar.text, "");
            mouseClick(line, line.width / 2, 10);
            fuzzyCompare(sound.positionMs, 15000, 80);
            compare(label.text, "Cmaj7");
            mouseDrag(line, line.width / 2, 10, line.width / 4, 0);
            verify(model.looping);
            fuzzyCompare(model.aMs, 15000, 80);
            fuzzyCompare(model.bMs, 20000, 80);
            mouseClick(button("rehearsalZoom"));
            compare(line.start, model.aMs);
            compare(line.end, model.bMs);
            compare(line.chordMarkers[0].label, "Cmaj7");
            compare(line.chordMarkers[0].left, 4);
            mouseClick(line, line.width * 0.75, 10);
            compare(label.text, "G");
            sound.seek(model.aMs);
            compare(label.text, "Cmaj7");
            model.chords = undefined;
            verify(!line.visible);
        }
        function test_denseChordLabels() {
            pane.width = pane.height;
            pane.textScale = 1.25;
            model.chords = Array.from({length: 100}, (_, i) => ({
                startMs: i * 200, endMs: (i + 1) * 200, label: i % 2 ? "D♭maj7" : "F#m7", bar: i + 1
            }));
            waitForRendering(pane);
            const line = button("rehearsalChords");
            verify(line.chordMarkers.length > 0 && line.chordMarkers.length < 100);
            let edge = 0;
            for (const marker of line.chordMarkers) {
                verify(marker.left >= edge);
                edge = marker.left + marker.length;
                verify(edge <= line.width);
            }
            sound.seek(5250);
            compare(line.currentLabel, "D♭maj7");
            compare(button("rehearsalChordBar").text, "第 2 小节");
        }
        function test_modelSelectionKeepsOptions() {
            model.analysisOptions = {
                mode: "mix", path: "", strings: true, start: 0, duration: 0,
                voices: 3, sensitivity: 0, bpm: 125, beat: 0, device: "cpu"
            };
            pane.restoreAnalysisOptions();
            model.ready = false;
            mouseClick(button("analysisRoformer"));
            compare(model.action[2], model.analysisOptions);
            mouseClick(button("startAnalysis"));
            compare(model.options, model.analysisOptions);
            model.cachedModel = "demucs";
            model.ready = false;
            mouseClick(button("analysisDemucs"));
            verify(!pane.editing);
            verify(button("resultDemucs").selected);
        }
        function test_experimentalStrings() {
            model.ready = false;
            const option = findChild(pane, "rehearsalStrings");
            const hint = findChild(pane, "rehearsalStringsHint");
            verify(!option.visible && !option.checked && !hint.visible);
            pane.advanced = true;
            verify(option.visible);
            option.click();
            verify(hint.visible && hint.text.includes("84 MB"));
            mouseClick(button("analysisRoformer"));
            compare(model.action[2].strings, true);
            mouseClick(button("startAnalysis"));
            compare(model.options.strings, true);
            pane.restoreAnalysisOptions();
            verify(!option.checked && !hint.visible);
        }
        // 协议可能只占第一行，整个文本框的中线可能正好落在两行之间。
        function termsLinkPoint(label) {
            for (let line = 0; line < label.lineCount; ++line) {
                const y = (line + 0.5) * label.height / label.lineCount;
                let x = 0;
                while (x < label.width && label.linkAt(x, y) !== "terms")
                    ++x;
                if (x >= label.width)
                    continue;
                const start = x;
                while (x < label.width && label.linkAt(x, y) === "terms")
                    ++x;
                return Qt.point((start + x) / 2, y);
            }
            return null;
        }
        function test_modelTerms() {
            model.ready = false;
            model.termsAccepted = false;
            const consent = button("rehearsalTerms");
            const start = button("startAnalysis");
            verify(!consent.checked && !start.enabled);
            const label = button("rehearsalModelTerms");
            for (const id of ["demucs", "roformer"]) {
                model.modelId = id;
                pane.textScale = id === "demucs" ? 1 : 1.25;
                waitForRendering(pane);
                const link = termsLinkPoint(label);
                verify(link !== null, id + " 协议链接不可点击，文字行数 " + label.lineCount);
                mouseClick(label, link.x, link.y);
                compare(model.action, ["terms", id]);
                verify(!consent.checked && !model.termsAccepted && !start.enabled);
            }
            mouseClick(consent, 8, consent.height / 2);
            verify(consent.checked && model.termsAccepted && start.enabled);
            model.busy = true;
            verify(!consent.visible && start.enabled);
            model.busy = false;
            verify(consent.checked);
            mouseClick(consent, 8, consent.height / 2);
            verify(!model.termsAccepted && !start.enabled);
            model.termsAccepted = true;
            verify(consent.checked && start.enabled);
        }
        function test_singleSongAndDownloads() {
            model.ready = false;
            for (const name of ["queueOriginal", "queueVocals", "queueNoDrums", "rehearsalRange", "rehearsalSourceMode"])
                verify(!findChild(pane, name));
            mouseClick(button("analysisRoformer"));
            verify(!findChild(pane, "rehearsalHuggingFace"));
            verify(!findChild(pane, "rehearsalMirror"));
            const hint = button("rehearsalModelHint");
            verify(hint.text.includes("按需下载") && hint.text.includes("353 MB"));
            verify(model.options === null);
            mouseClick(button("startAnalysis"));
            compare(model.options.mode, "mix");
            model.queueMix = "noDrums";
            verify(button("queueHint").text.includes("设置 → 音乐工作室"));
            verify(hint.visible && hint.text.includes("BS-RoFormer-SW"));
            verify(!findChild(pane, "startAnalysis").visible);
            mouseClick(button("rehearsalClose"));
            compare(model.action, ["close"]);
            compare(model.queueMix, "noDrums");
        }
        function test_queueProgressAndPlayback() {
            model.ready = false;
            model.queueMix = "vocals";
            model.queueBusy = true;
            model.queueProgress = 0.42;
            model.queueWaiting = true;
            model.queueStatus = "当前曲 · 本地测试歌曲";
            waitForRendering(pane);
            compare(button("queuePercent").text, "42%");
            model.engine.download = {received: 5000, total: 10000, speed: "1.5 KB/s", eta: "预计剩余 00:04"};
            compare(button("queuePercent").text, "50%");
            compare(button("downloadEta").text, "预计剩余 00:04");
            model.engine.download = {};
            compare(button("queuePercent").text, "42%");
            compare(button("queueStatus").text, model.queueStatus);
            compare(button("queuePlay").text, "播放");
            verify(button("queueClock").text.includes("就绪后保持暂停"));
            verify(button("queueClock").text.includes("00:15 / 03:05"));
            mouseClick(button("queuePlay"));
            verify(model.queuePlaying);
            compare(button("queuePlay").text, "暂停");
            verify(button("queueClock").text.includes("等待分轨"));
            model.queueWaiting = false;
            verify(button("queueClock").text.includes("播放中"));
            model.queueStatus = "下一首 · 新歌";
            model.queueProgress = 0.12;
            compare(button("queueStatus").text, model.queueStatus);
            compare(button("queuePercent").text, "12%");
            mouseClick(button("queuePlay"));
            verify(!model.queuePlaying);
            mouseClick(button("queueNext"));
            compare(model.action, ["next"]);
            verify(!findChild(pane, "queueRetry").visible);
            model.queueBusy = false;
            model.queueFailed = true;
            model.queueStatus = "下一首 · 连接失败";
            waitForRendering(pane);
            verify(!findChild(pane, "queuePercent").visible);
            compare(button("queueStatus").text, model.queueStatus);
            mouseClick(button("queueRetry"));
            compare(model.action, ["retry"]);
        }
        function test_studioThemes() {
            model.ready = false;
            verify(button("studioHeading").text.includes("音乐工作室"));
            const panel = button("rehearsalAnalysisPanel");
            const start = button("startAnalysis");
            const terms = button("rehearsalTerms").indicator;
            for (const theme of ["light", "dark", "glass", "dark"]) {
                pane.dark = theme !== "light";
                pane.glass = theme === "glass";
                compare(panel.color.a, pane.glass ? 0 : 1);
                compare(start.background.radius > 0, pane.glass);
                compare(button("analysisDemucs").background.radius, start.background.radius);
                compare(terms.radius, terms.width / 2);
            }
            model.ready = true;
            const work = button("rehearsalWorkspace");
            mouseClick(button("rehearsalDevices"));
            const device = button("rehearsalDevicePanel");
            for (const glass of [true, false]) {
                pane.glass = glass;
                compare(work.color.a, 1);
                compare(device.color.a, glass ? 0 : 1);
                compare(button("rehearsalOutput").background.radius > 0, glass);
                compare(button("rehearsalPlay").background.radius > 0, glass);
            }
        }
        function test_sliderHandle() {
            model.ready = false;
            pane.dark = true;
            const slider = button("studioSensitivity");
            const thumb = slider.handle;
            compare(thumb.radius, 0);
            verify(thumb.width < thumb.height);
            pane.glass = true;
            compare(thumb.width, thumb.height);
            compare(thumb.radius, thumb.width / 2);
            const diameter = thumb.width;
            const y = slider.height / 2;
            for (const value of [0, 0.5, 1]) {
                slider.value = value;
                const x = thumb.x + thumb.width / 2;
                mousePress(slider, x, y);
                verify(slider.pressed);
                compare(thumb.width, diameter);
                fuzzyCompare(thumb.x + thumb.width / 2, x, 1);
                compare(thumb.radius, thumb.width / 2);
                mouseRelease(slider, x, y);
                compare(slider.value, value);
            }
            mousePress(slider, thumb.x + thumb.width / 2, y);
            mouseMove(slider, 0, y);
            compare(slider.value, 0);
            mouseMove(slider, slider.width, y);
            mouseRelease(slider, slider.width, y);
            pane.glass = false;
            compare(thumb.radius, 0);
            compare(slider.value, 1);
        }
        function test_workspaceTransition() {
            pane.motionEnabled = true;
            model.ready = false;
            const panel = button("rehearsalAnalysisPanel");
            tryVerify(() => pane.sheetReveal === 1);
            tryVerify(() => pane.workReveal === 0);
            const box = panel.mapToItem(pane, 0, 0, panel.width, panel.height);
            fuzzyCompare(box.width, pane.sheetBounds.width, 1);
            fuzzyCompare(box.height, pane.sheetBounds.height, 1);
            model.ready = true;
            const work = button("rehearsalWorkspace");
            tryVerify(() => pane.workReveal === 1);
            compare(work.y, 0);
            compare(work.height, pane.height);
            mouseClick(button("rehearsalDevices"));
            const device = button("rehearsalDevicePanel");
            tryVerify(() => pane.deviceReveal === 1);
            fuzzyCompare(device.x, box.x, 1);
            fuzzyCompare(device.y, box.y, 1);
            pane.back();
            tryVerify(() => pane.deviceReveal === 0);
            mouseClick(button("rehearsalWorkClose"));
            verify(pane.closing);
            compare(model.action, []);
            tryVerify(() => pane.workReveal === 0);
            tryVerify(() => model.action[0] === "close");
        }
        function test_pointerZoomAndTransport() {
            const lane = button("rehearsalTimeline_voice_1");
            const ruler = button("rehearsalRuler");
            const x = Math.round(lane.width * 0.25);
            const time = lane.timeAt(x);
            mouseWheel(lane, x, 15, 0, 120);
            verify(pane.zoomed);
            fuzzyCompare(lane.timeAt(x), time, 1);
            compare(ruler.span, lane.span);
            compare(sound.positionMs, 11000);
            mouseWheel(lane, x, 15, 0, -120);
            verify(!pane.zoomed);
            compare(button("rehearsalPlayState").text, "已暂停");
            mouseClick(button("rehearsalPlay"));
            compare(button("rehearsalPlayState").text, "播放中");
            model.looping = true;
            verify(button("rehearsalPlayState").text.includes("循环"));
        }
        function dragLane(id, target, x, y) {
            const lane = button("rehearsalLane_" + id);
            const to = lane.mapFromItem(target, x, y);
            mousePress(lane, 8, 8);
            mouseMove(lane, to.x, to.y, 5, Qt.LeftButton);
            mouseRelease(lane, to.x, to.y);
        }
        function test_trackOrder() {
            model.tracks = [model.voiceTracks[0],
                {id: "piano", label: "钢琴", group: true, audio: true},
                {id: "right", parentId: "piano", label: "右手", midi: true},
                {id: "left", parentId: "piano", label: "左手", midi: true},
                {id: "bass", label: "贝斯", audio: true}];
            const rows = button("studioTrackList");
            const ids = () => rows.lanes.map(t => t.id);
            const h = rows.rowHeight;
            waitForRendering(rows);
            compare(ids(), ["voice_1", "piano", "bass"]);
            dragLane("voice_1", rows, 20, 1.75 * h);
            compare(ids(), ["piano", "voice_1", "bass"]);
            compare(model.action, []);
            compare(model.tracks[0].id, "voice_1");
            mouseClick(button("rehearsalSolo_voice_1"));
            compare(model.action, ["voice_1", "solo", 0]);
            mouseClick(button("rehearsalLane_piano"));
            compare(ids(), ["piano", "right", "left", "voice_1", "bass"]);
            waitForRendering(rows);
            dragLane("left", rows, 20, 8);
            compare(ids(), ["piano", "left", "right", "voice_1", "bass"]);
            dragLane("piano", rows, 20, 3.75 * h);
            compare(ids(), ["voice_1", "piano", "left", "right", "bass"]);
            verify(pane.pianoOpen);
            model.tracks = model.tracks.slice();
            compare(ids(), ["voice_1", "piano", "left", "right", "bass"]);
            model.songIdentity = "different";
            compare(ids(), ["voice_1", "piano", "right", "left", "bass"]);
        }
        function test_trackDragOut() {
            model.tracks = [model.voiceTracks[0], {id: "notes", label: "旋律", midi: true}];
            const rows = button("studioTrackList");
            waitForRendering(rows);
            dragLane("voice_1", pane, -5, 200);
            compare(model.action, ["drag", "voice_1"]);
            verify(!rows.dragging && !rows.pressedId);
            model.action = [];
            dragLane("notes", pane, 1, 200);
            compare(model.action, []);
            model.canExport = false;
            dragLane("voice_1", pane, 1, 200);
            compare(model.action, []);
            dragLane("voice_1", rows, 20, 1.8 * rows.rowHeight);
            compare(rows.lanes[0].id, "notes");
        }
        function test_trackAutoScrollAndCancel() {
            model.tracks = Array.from({length: 20}, (_, i) => ({id: "lane" + i, label: "音轨" + i, audio: true}));
            const rows = button("studioTrackList");
            waitForRendering(rows);
            const lane = button("rehearsalLane_lane0");
            const to = lane.mapFromItem(rows, 24, rows.height - 6);
            mousePress(lane, 8, 8);
            mouseMove(lane, to.x, to.y, 5, Qt.LeftButton);
            tryVerify(() => rows.contentY > 0);
            keyClick(Qt.Key_Escape);
            verify(!rows.dragging && !rows.pressedId);
            mouseRelease(rows, 24, rows.height - 6);
            compare(rows.lanes[0].id, "lane0");
            compare(model.action, []);
        }
        function test_trackExportMenu() {
            const name = button("rehearsalLane_voice_1");
            mouseClick(name, 8, 8, Qt.RightButton);
            const menu = button("rehearsalExportMenu");
            compare(menu.lane.id, "voice_1");
            verify(button("rehearsalExportAudio").enabled);
            verify(button("rehearsalExportMidi").enabled);
            model.canExport = false;
            verify(!button("rehearsalExportAudio").enabled);
            verify(!button("rehearsalExportMidi").enabled);
            menu.close();
        }
        function test_excerpt() {
            mouseClick(button("rehearsalSolo_voice_1"));
            compare(model.action, ["voice_1", "solo", 0]);
            const ruler = button("rehearsalRuler");
            mouseClick(ruler, ruler.width / 2, 10);
            fuzzyCompare(sound.positionMs, 15000, 80);
            mouseDrag(ruler, ruler.width * 0.75, 10, -ruler.width / 2, 0);
            verify(model.looping);
            fuzzyCompare(model.aMs, 10000, 80);
            fuzzyCompare(model.bMs, 20000, 80);
            compare(sound.positionMs, model.aMs);
            mouseClick(button("rehearsalPlay"));
            verify(sound.playing);
        }
        function test_portrait() {
            mouseClick(button("rehearsalKaraoke"));
            verify(model.karaoke);
            waitForRendering(pane);
            mouseClick(button("rehearsalGuide"));
            verify(model.guide);
            sound.mic = true;
            pane.width = pane.height - 1;
            waitForRendering(pane);
            mouseClick(button("rehearsalStopMic"));
            verify(!sound.mic);
            pane.width = pane.height;
            verify(button("rehearsalGuide").selected);
        }
        function test_instrumental() {
            model.lines = [];
            model.lineIndex = -1;
            model.leadId = "";
            model.vocalState = "instrumental";
            model.tracks = [
                {
                    id: "piano",
                    label: "钢琴",
                    audio: true,
                    gain: 1,
                    notes: [[60, 4, 7, 89]]
                }
            ];
            mouseClick(button("rehearsalKaraoke"));
            const live = button("rehearsalStage");
            sound.mic = true;
            sound.pitchMidi = 40;
            verify(!live.comparing);
            verify(live.noteRange[0] <= 40 && live.noteRange[1] >= 80);
            compare(button("rehearsalIntonation").text, "");
            verify(button("rehearsalLegend").text.includes("纯音乐"));
            const voice = button("rehearsalVoice");
            compare(voice.displayText, "自由哼唱");
            verify(!voice.enabled);
            verify(!button("rehearsalGuide").enabled);
            // A faint vocal candidate is never scored until explicitly selected.
            model.tracks = model.voiceTracks;
            verify(voice.enabled);
            verify(!live.comparing);
            waitForRendering(pane);
            mouseClick(voice);
            tryCompare(voice.popup, "visible", true);
            keyClick(Qt.Key_Down);
            keyClick(Qt.Key_Return);
            compare(model.action, ["voice_1", "lead", 0]);
            verify(button("rehearsalGuide").enabled);
            compare(voice.displayText, "人声 1");
            verify(live.comparing);
        }
        function test_backingRetainsManualChoice() {
            model.lines = [];
            model.lineIndex = -1;
            model.leadId = "";
            model.vocalState = "accompaniment";
            model.tracks = model.voiceTracks;
            mouseClick(button("rehearsalKaraoke"));
            verify(button("rehearsalLegend").text.includes("伴奏版"));
            verify(!button("rehearsalStage").comparing);
            verify(button("rehearsalVoice").enabled);
            verify(!button("rehearsalGuide").enabled);
            model.track("voice_1", "lead", 0);
            verify(button("rehearsalGuide").enabled);
        }
        function test_headphonesAndMicrophone() {
            pane.devices = true;
            sound.outputIndex = 1;
            sound.inputIndex = 1;
            sound.outputs = ["Speakers", "Headphones"];
            sound.inputs = ["Internal", "USB mic"];
            compare(button("rehearsalOutput").displayText, "Headphones");
            compare(button("rehearsalInput").displayText, "USB mic");
            sound.outputs = ["Speakers", "Headphones", "HDMI"];
            compare(button("rehearsalOutput").currentIndex, 1);
            pane.devices = false;
        }
        function test_recommendedVoiceOnLoad() {
            model.leadId = "voice_2";
            model.tracks = [model.voiceTracks[0],
                {
                    id: "voice_2",
                    label: "人声 2",
                    audio: true,
                    vocal: true,
                    gain: 1,
                    notes: [[64, 4, 7, 90]]
                }
            ];
            mouseClick(button("rehearsalKaraoke"));
            const selector = button("rehearsalVoice");
            compare(selector.displayText, "人声 2");
            compare(selector.currentIndex, 1);
            compare(button("rehearsalStage").target, 64);
        }
        function test_missingLyrics() {
            model.lines = [];
            model.lineIndex = -1;
            mouseClick(button("rehearsalKaraoke"));
            sound.mic = true;
            verify(button("rehearsalStage").accurate);
            verify(button("rehearsalNextLyric").text.includes("暂无同步歌词"));
            const sentences = findChild(pane, "rehearsalSentences");
            verify(!sentences.enabled && !sentences.visible);
            const controls = button("rehearsalFreeLoop");
            waitForRendering(pane);
            mouseClick(findChild(controls, "setA"));
            sound.seek(18000);
            mouseClick(findChild(controls, "setB"));
            mouseClick(findChild(controls, "toggleRange"));
            compare(model.aMs, 11000);
            compare(model.bMs, 18000);
            verify(model.looping);
            model.lines = model.timedLines;
            model.lineIndex = 0;
            verify(sentences.enabled && sentences.visible);
            verify(!controls.visible);
        }
        function test_uncertain() {
            model.vocalState = "uncertain";
            mouseClick(button("rehearsalKaraoke"));
            verify(button("rehearsalLegend").text.includes("人声不明确"));
            compare(button("rehearsalVoice").displayText, "人声 1");
            verify(button("rehearsalSentences").enabled);
        }
        function test_pitchLatency() {
            sound.playing = true;
            sound.mic = true;
            sound.rate = 0.5;
            sound.pitchMidi = 48;
            sound.positionMs = 12050;
            sound.latencyMs = 100;
            verify(stage.accurate);
            sound.positionMs = 12065;
            verify(!stage.comparing);
            sound.positionMs = 12050;
            sound.latencyMs = 0;
            verify(!stage.comparing);
        }
    }
}
