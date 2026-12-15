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
            function install() { approvalRequired = false; installing = true; }
            function decline() { approvalRequired = false; }
            function showModels() { model.action = ["models"]; }
            function showCache() { model.action = ["cache"]; }
        }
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
            model.engine.installed = true;
            model.engine.installing = false;
            model.engine.approvalRequired = false;
            pane.devices = false;
            pane.setup = false;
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
            pane.path = "file:///unsaved.wav";
            mouseClick(button("resultRoformer"));
            compare(model.modelId, "roformer");
            verify(model.action[2] === undefined);
            verify(!model.ready);
            verify(model.options === null);
            compare(pane.path, "");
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
            button("rehearsalRange").currentIndex = 1;
            pane.advanced = true;
            for (const field of ["Start", "Duration", "Bpm", "BeatAt"])
                button("rehearsal" + field).text = ".";
            mouseClick(button("startAnalysis"));
            compare(model.options.start, 0);
            compare(model.options.duration, 0);
            compare(model.options.bpm, 0);
            compare(model.options.beat, -1);
            button("rehearsalBeatAt").text = "0";
            compare(pane.analysisOptions().beat, 0);
            button("rehearsalStart").text = "1.75";
            compare(pane.analysisOptions().start, 1.75);
        }
        function test_resetFormOnSongAndOptionsChange() {
            model.ready = false;
            pane.path = "file:///edited.wav";
            model.progress = 0.5;
            model.analysisOptions = {mode: "mix"};
            compare(pane.path, "file:///edited.wav");
            model.queueMix = "vocals";
            model.songIdentity = "another-track-with-the-same-title";
            model.queueMix = "off";
            compare(pane.path, "");
            model.analysisOptions = {mode: "stems", path: "file:///folder", voices: 2};
            compare(pane.path, "file:///folder");
            compare(pane.analysisOptions().voices, 2);
            model.analysisOptions = {};
            compare(pane.analysisOptions().mode, "mix");
            compare(pane.analysisOptions().voices, 4);
            compare(pane.path, "");
        }
        function test_compactEscapeClosesDespiteHiddenPanels() {
            pane.setup = true;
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
                    verify(left >= 0 && left + control.width <= pane.width);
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
                mode: "mix", path: "file:///song.wav", strings: true, start: 22.5, duration: 15,
                voices: 3, sensitivity: 0, bpm: 125, beat: 0, device: "cpu"
            };
            pane.restoreAnalysisOptions();
            pane.setup = true;
            mouseClick(button("analysisRoformer"));
            compare(model.action[2], model.analysisOptions);
            mouseClick(button("startAnalysis"));
            compare(model.options, model.analysisOptions);
            model.cachedModel = "demucs";
            pane.setup = true;
            mouseClick(button("analysisDemucs"));
            verify(!pane.setup);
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
            const source = button("rehearsalSourceMode");
            for (const index of [1, 2]) {
                source.currentIndex = index;
                verify(!option.visible && !hint.visible);
                compare(pane.analysisOptions().strings, false);
            }
            source.currentIndex = 0;
            compare(pane.analysisOptions().strings, true);
            pane.restoreAnalysisOptions();
            verify(!option.checked && !hint.visible);
        }
        function test_importSkipsModel() {
            model.analysisOptions = {mode: "stems"};
            pane.restoreAnalysisOptions();
            verify(!findChild(pane, "resultRoformer").visible);
            pane.setup = true;
            verify(!findChild(pane, "analysisRoformer").visible);
            button("rehearsalSourceMode").currentIndex = 1;
            verify(!findChild(pane, "analysisDemucs").visible);
            button("rehearsalSourceMode").currentIndex = 0;
            verify(button("analysisDemucs").visible);
        }
        function test_queueModes() {
            model.ready = false;
            waitForRendering(pane);
            verify(button("queueOriginal").selected);
            verify(button("queueHint").text.includes("自动预拆下一首"));
            mouseClick(button("queueVocals"));
            compare(model.queueMix, "vocals");
            verify(button("queueVocals").selected);
            verify(button("queueHint").text.includes("关闭排练室后仍然生效"));
            verify(button("queueHint").text.includes("HTDemucs"));
            verify(button("queueHint").text.includes("切回「原声」可换模型"));
            model.modelId = "roformer";
            verify(button("queueHint").text.includes("BS-RoFormer-SW"));
            verify(!findChild(pane, "singleSongOptions").visible);
            verify(!findChild(pane, "analysisDemucs").visible);
            verify(!findChild(pane, "startAnalysis").visible);
            verify(!findChild(pane, "startAnalysis").enabled);
            mouseClick(button("queueNoDrums"));
            compare(model.queueMix, "noDrums");
            verify(button("queueNoDrums").selected);
            mouseClick(button("rehearsalClose"));
            compare(model.action, ["close"]);
            compare(model.queueMix, "noDrums");
            mouseClick(button("queueOriginal"));
            compare(model.queueMix, "off");
            verify(button("startAnalysis").enabled);
            verify(button("singleSongOptions").visible);
            verify(!findChild(pane, "queuePlay").visible);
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
        function test_queueBlocked() {
            model.ready = false;
            model.shuffle = true;
            waitForRendering(pane);
            verify(button("queueHint").text.includes("随机播放"));
            verify(!button("queueVocals").enabled);
            verify(!button("queueNoDrums").enabled);
            verify(button("startAnalysis").enabled);
            model.shuffle = false;
            model.busy = true;
            verify(!button("queueVocals").enabled);
            verify(!button("queueNoDrums").enabled);
            compare(button("startAnalysis").text, "取消分析");
            model.busy = false;
            verify(button("queueVocals").enabled);
            verify(button("queueNoDrums").enabled);
        }
        function test_queueFromReadySession() {
            mouseClick(button("rehearsalQueueSettings"));
            waitForRendering(pane);
            verify(pane.setup);
            mouseClick(button("queueNoDrums"));
            compare(model.queueMix, "noDrums");
            verify(!pane.setup);
            verify(!findChild(pane, "rehearsalKaraoke").visible);
            verify(!findChild(pane, "rehearsalPlay").enabled);
            compare(button("rehearsalClose").text, "关闭");
            pane.width = pane.height - 1;
            waitForRendering(pane);
            verify(!findChild(pane, "queuePlay").visible);
            pane.width = pane.height;
            waitForRendering(pane);
            compare(button("queueNoDrums").selected, true);
            mouseClick(button("queueOriginal"));
            verify(button("rehearsalKaraoke").enabled);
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
            verify(pane.songHint.includes("伴奏版"));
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
