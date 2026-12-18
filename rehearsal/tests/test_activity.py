"""The desktop band follows source time without creating an additional audio cache."""
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
import soundfile as sf

from rehearsal.polytrack import activity, demucs_onnx, roformer_onnx
from rehearsal.polytrack.audio import PARTS, RATE
from rehearsal import worker


class ActivityTests(unittest.TestCase):
    def test_gate_smoothing_and_stereo(self):
        mix = np.full((4037, 2), .2, "f")
        stem = mix * .02  # persistent leakage well below the onset threshold
        stem[1000:1400] = (.05, -.05)
        stem[1500:1700] = (.04, -.04)
        stem[1700:1850] = .015  # quieter release
        stem[2600:2650] = .08  # one short click
        stem[3800:] = .1
        original = stem.copy()
        result = activity.stem_activity(mix, {"guitar": stem, "drums": stem, "piano": mix * .01}, 1000)
        self.assertEqual(set(result), set(PARTS))
        self.assertEqual(result["guitar"], [[960, 2020], [3760, 4037]])
        self.assertEqual(result["drums"], [[960, 2020], [2560, 2820], [3760, 4037]])
        for key in ("vocals", "piano", "bass", "other"):
            self.assertFalse(result[key])
        np.testing.assert_array_equal(stem, original)

    def test_gaps_do_not_restart_without_a_clear_onset(self):
        mix = np.full((1000, 2), .2, "f")
        part = mix * .08
        part[:200] = .05
        part[200:250] = 0
        self.assertEqual(activity.stem_activity(mix, {"bass": part}, 1000)["bass"], [[0, 370]])
        self.assertFalse(activity.stem_activity(mix * 0, {"bass": part}, 1000)["bass"])
        self.assertFalse(activity.stem_activity(mix * .005, {"bass": mix * .005}, 1000)["bass"])

    def test_live_envelopes_match_whole_song_across_partial_frames(self):
        mix = np.full((3037, 2), .4, "f")
        mix[:1000] = .01
        guitar = mix * .01
        guitar[:1000] = .004  # too quiet relative to the whole song
        guitar[1300:1750] = .2
        guitar[2950:] = .3
        tracker = activity.ActivityProgress(mix, rate=1000)
        for end in (17, 910, 1388, 1531, 2010, 3037):
            tracker.update({"guitar": guitar[:end]})
            if end == 17:
                self.assertIsNone(tracker.activity)
            elif end == 910:
                self.assertFalse(tracker.activity["guitar"])
            elif end == 1531:
                self.assertEqual(tracker.activity["guitar"], [[1260, 1500]])
        self.assertEqual(tracker.activity, activity.stem_activity(mix, {"guitar": guitar}, 1000))
        self.assertEqual(tracker.activity["guitar"], [[1260, 1920], [2910, 3037]])

    def test_both_separators_only_publish_final_samples_without_extra_inference(self):
        for model, predict in ((demucs_onnx, "_predict"), (roformer_onnx, "predict")):
            for size in (14501, model.SEGMENT + 71, model.SEGMENT + model.STRIDE + 121):
                with self.subTest(model=model, size=size), patch.object(model, "_session"), \
                        patch.object(model, predict) as forward:
                    x = np.random.default_rng(42).uniform(-.2, .2, (size, 2)).astype("f")
                    # Different predictions in overlapping windows make any
                    # early publication of unfinished samples observable.
                    forward.side_effect = lambda _, wave, *args: np.repeat(
                        wave[None] * forward.call_count, 6, axis=0)
                    progress = []
                    expected = model.separate(x, "cpu", None, progress.append)
                    calls = forward.call_count
                    forward.reset_mock()
                    lengths = []

                    def on_stems(stems):
                        lengths.append(len(stems["piano"]))
                        self.assertEqual(len(lengths), forward.call_count)
                        for name, y in stems.items():
                            self.assertFalse(y.flags.writeable)
                            np.testing.assert_array_equal(y, expected[name][:len(y)])

                    live_progress = []
                    result = model.separate(x, "cpu", None, live_progress.append, on_stems=on_stems)
                    self.assertEqual(live_progress, progress)
                    self.assertEqual(forward.call_count, calls)
                    self.assertEqual(lengths, sorted(set(lengths)))
                    self.assertEqual(lengths[-1], size)
                    if size > model.SEGMENT:
                        safe = model.STRIDE if model is demucs_onnx else min(model.STRIDE, size - model.SEGMENT)
                        self.assertEqual(lengths[0], safe)
                    for name, y in result.items():
                        self.assertTrue(y.flags.writeable)
                        np.testing.assert_array_equal(y, expected[name])

    def test_recordings_skip_padding_and_do_not_duplicate_midi_children(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "audio").mkdir()
            mix = np.ones((RATE * 6 + 11, 2), "f") * .2
            sf.write(folder / "original.wav", mix, RATE)
            rows = [{"id": "piano_high", "audio": ""}]
            pad = 11113
            for key in ("voice_1", "piano", "strings", "violin", "cello"):
                name = "audio/" + key + ".wav"
                y = np.zeros((len(mix) + pad, 2), "f")
                y[pad + 3*RATE:pad + 5*RATE] = .08
                sf.write(folder / name, y, RATE)
                rows.append(dict(id=key, audio=name))
            result = activity.recording_activity(folder, rows, pad * 1000 / RATE)
            self.assertEqual(set(result), {"voice_1", "piano", "strings", "violin", "cello"})
            self.assertTrue(all(section == [[2960, 5170]] for section in result.values()))


class BandWorkerTests(unittest.TestCase):
    def test_band_progress_reaches_stdout_before_next_forward(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            request = folder / "request.json"
            options = dict(purpose="band", cache=False, model="roformer", device="dml")
            request.write_text(json.dumps(dict(job="band", path="unused", options=options)))
            sound = np.full((RATE * 9 + 35, 2), .2, "f")
            output = io.StringIO()

            def predict(session, wave):
                if forward.call_count == 2:
                    event = json.loads(output.getvalue().splitlines()[-1])
                    self.assertEqual(event["type"], "analysis.progress")
                    self.assertEqual(event["activity"]["piano"], [[0, 3000]])
                    self.assertFalse(event["activity"]["drums"])
                stems = np.zeros((6, *wave.shape), "f")
                stems[roformer_onnx.SOURCES.index("piano")] = wave
                return stems

            with patch.object(worker, "cache_dir", return_value=folder), \
                    patch("rehearsal.polytrack.audio.decode", return_value=sound), \
                    patch.object(roformer_onnx, "model_path"), patch.object(roformer_onnx, "_session"), \
                    patch.object(roformer_onnx, "predict", side_effect=predict) as forward, \
                    patch("sys.__stdout__", output):
                self.assertEqual(worker.main(request), 0, output.getvalue())
            self.assertEqual(forward.call_count, 3)
            lines = output.getvalue().splitlines()
            self.assertLess(max(map(len, lines)), 65536)
            events = list(map(json.loads, lines))
            updates = [e["activity"] for e in events if "activity" in e]
            self.assertEqual([u["piano"] for u in updates], [[[0, 3000]], [[0, 5000]], [[0, 9000]]])
            self.assertEqual(events[-1]["type"], "analysis.ready")
            final = json.loads(Path(events[-1]["manifest"]).read_text(encoding="utf8"))
            self.assertEqual(final["activity"], updates[-1])

    def test_band_and_continuous_share_one_pass_without_transcription(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            sound = np.full((RATE, 2), .3, "f")
            steps = []
            options = dict(purpose="band", cache=False, model="roformer", device="dml")
            request = dict(path="ignored", options=options)
            staging = folder / ".working-band"
            staging.mkdir()
            (staging / ".rhine-temporary").touch()

            def fake_separate(mix, device, report, *, model, on_download=None):
                self.assertEqual((device, model), ("dml", "roformer"))
                if on_download:
                    on_download(dict(received=45, total=100))
                    on_download(dict(received=100, total=100))
                report(1.)
                return {"vocals": mix * .4, "drums": mix * .6, "other": mix * 0}

            with patch.object(worker, "cache_dir", return_value=folder), \
                    patch("rehearsal.polytrack.audio.decode", side_effect=lambda _: sound.copy()), \
                    patch("rehearsal.polytrack.audio.separate", side_effect=fake_separate) as split, \
                    patch("rehearsal.polytrack.cli.run", side_effect=AssertionError("transcription")), \
                    patch.object(worker, "fingerprint", side_effect=AssertionError("persistent cache")):
                with patch.object(sf, "write", side_effect=AssertionError("no recordings")):
                    manifest = worker.analyze(request, lambda _, p: steps.append(p), staging=staging)
                self.assertEqual(split.call_count, 1)
                self.assertEqual(steps, sorted(steps))
                self.assertRegex(manifest.parent.name, "^session-[0-9a-f]{32}$")
                self.assertEqual((staging / "published").read_text(encoding="utf8"), manifest.parent.name)
                self.assertEqual({p.name for p in manifest.parent.iterdir()}, {".rhine-temporary", "manifest.json"})
                data = json.loads(manifest.read_text(encoding="utf8"))
                self.assertEqual((data["model"], data["backendLabel"]), ("roformer", "DirectML"))
                self.assertEqual((data["purpose"], data["cache"], data["durationMs"]), ("band", False, 1000))
                self.assertEqual(worker.guide_for_lyrics(data, None), "")
                self.assertEqual(data["activity"]["vocals"], [[0, 1000]])
                self.assertFalse(data["activity"]["bass"])
                options["purpose"] = "continuous"
                stages = []
                path = worker.analyze(request, lambda stage, p, **extra: stages.append((stage, p, extra)))
                first = next(i for i, (_, _, extra) in enumerate(stages) if "download" in extra)
                self.assertIn("下载分轨模型", stages[first][0])
                self.assertEqual(stages[first][1:], (.06, {"download": {"received": 45, "total": 100}}))
                self.assertEqual(stages[first + 2], stages[first - 1])
                continuous = json.loads(path.read_text(encoding="utf8"))
                self.assertEqual(continuous["activity"], data["activity"])
                self.assertEqual(split.call_count, 2)

    def test_band_requires_uncached_complete_mix(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(worker, "cache_dir", return_value=Path(tmp)):
            for bad in (dict(cache=True), dict(cache=None), dict(start=.1), dict(duration=2),
                        dict(mode="vocals"), dict(mode="stems"), dict(strings=True)):
                opts = dict(purpose="band", cache=False)
                opts.update(bad)
                with self.subTest(bad=bad), self.assertRaises(ValueError):
                    worker.analyze(dict(path="ignored", options=opts), lambda *_: None)

    def test_cache_gains_activity_without_reanalysis(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(worker, "cache_dir", return_value=Path(tmp)):
            root = Path(tmp)
            src = root / "input.wav"
            x = np.full((RATE, 2), .15, "f")
            sf.write(src, x, RATE)
            request = dict(path=str(src), options=dict(cache=True, device="cpu"))
            dest = root / worker.fingerprint(worker.parameters(request))
            (dest / "audio").mkdir(parents=True)
            sf.write(dest / "original.wav", x, RATE)
            sf.write(dest / "audio/piano.wav", x, RATE)
            manifest = dest / "manifest.json"
            manifest.write_text(json.dumps(dict(version=1, leadInMs=0, durationMs=1000, startMs=0,
                beat0Ms=0, bpm=120, leadId="", original="original.wav", cache=True,
                fingerprint=dest.name, tracks=[dict(id="piano", audio="audio/piano.wav", midi="", notes=[])])),
                encoding="utf8")
            with patch("rehearsal.polytrack.cli.run", side_effect=AssertionError("re-analysis")):
                actual = worker.analyze(request, lambda *_: None)
            self.assertEqual(actual, manifest)
            self.assertEqual(json.loads(actual.read_text(encoding="utf8"))["activity"], {"piano": [[0, 1000]]})
