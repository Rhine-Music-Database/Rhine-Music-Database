"""Session behavior independent of Qt, system audio and the player lyric provider."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

import numpy as np
import soundfile as sf

from rehearsal.polytrack import demucs_onnx
from rehearsal.polytrack.vocals import backing_version, guide_state, vocal_state
from rehearsal import worker


def _separate_with_session(mix, device, *args, **kwargs):
    session = demucs_onnx._session(b"model", device)
    demucs_onnx.run_model(session, [], {})
    return dict(vocals=mix.copy(), drums=mix*0, other=mix*0)


class SessionTest(unittest.TestCase):
    def test_auto_fallback_rekeys_sessions_and_explicit_device_remains_strict(self):
        cpu = "CPUExecutionProvider"
        scenarios = [("dml", None, "init"), ("cuda", "band", "provider"), ("dml", "continuous", "run")]
        for device, purpose, failure in scenarios:
            with self.subTest(purpose=purpose), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                src = root / "song.wav"
                sf.write(src, .15 * np.sin(np.arange(22050) * .1), 44100)
                options = dict(bpm=120)
                if purpose:
                    options.update(purpose=purpose, cache=False)
                request = dict(path=str(src), options=options)
                gpu = demucs_onnx.PROVIDERS[device]
                broken = Mock()
                broken.get_providers.return_value = [cpu] if failure == "provider" else [gpu, cpu]
                broken.run.side_effect = RuntimeError("no GPU memory")
                if failure == "init":
                    broken = RuntimeError("no GPU")
                steps = []
                with patch.object(worker, "cache_dir", return_value=root), \
                        patch("onnxruntime.get_available_providers", return_value=[gpu, cpu]), \
                        patch("onnxruntime.InferenceSession", side_effect=[broken, Mock(), broken]), \
                        patch("rehearsal.polytrack.cli.separate", _separate_with_session), \
                        patch("rehearsal.polytrack.audio.separate", _separate_with_session), \
                        patch("rehearsal.polytrack.cli.trace_voices", return_value=[]):
                    manifest = worker.analyze(request, lambda step, _: steps.append(step))
                    data = json.loads(manifest.read_text(encoding="utf8"))
                    self.assertEqual(data["backendLabel"], "CPU")
                    self.assertIn(" · CPU · ", steps[-1])
                    if not purpose:
                        self.assertFalse((root / worker.fingerprint(worker.parameters(request))).exists())
                        options.update(device="cpu")
                        self.assertEqual(manifest.parent.name, worker.fingerprint(worker.parameters(request)))
                        self.assertEqual(data["fingerprint"], manifest.parent.name)
                    options.update(device=device)
                    with self.assertRaises(demucs_onnx.AcceleratorError):
                        worker.analyze(request, lambda *_: None)

    def test_automatic_dml_adapter_order_fallback_and_cache(self):
        adapters = [dict(index=0, name="Integrated GPU", integrated=True),
                    dict(index=1, name="Discrete GPU", integrated=False)]
        dml, cpu = "DmlExecutionProvider", "CPUExecutionProvider"
        integrated, discrete = [(dml, {"device_id": str(a["index"])}) for a in adapters]
        working, broken = Mock(), Mock()
        working.get_providers.return_value = broken.get_providers.return_value = [dml, cpu]
        broken.run.side_effect = RuntimeError("out of GPU memory")
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        src = root / "song.wav"
        sf.write(src, .15 * np.sin(np.arange(22050) * .1), 44100)
        self.enterContext(patch.dict(os.environ))
        for name in ("RHINE_DML_ADAPTER", "DESKPET_DML_ADAPTER"):
            os.environ.pop(name, None)
        self.enterContext(patch.object(worker, "cache_dir", return_value=root))
        self.enterContext(patch("onnxruntime.get_available_providers", return_value=[dml, cpu]))
        create = self.enterContext(patch("onnxruntime.InferenceSession"))
        self.enterContext(patch("rehearsal.polytrack.cli.separate", _separate_with_session))
        self.enterContext(patch("rehearsal.polytrack.cli.trace_voices", return_value=[]))

        def analyze(sessions, expected=None, devices=adapters, **options):
            create.reset_mock()
            create.side_effect = sessions
            request = dict(path=str(src), options=dict(bpm=120, **options), dmlAdapters=devices)
            manifest = worker.analyze(request, lambda *_: None)
            self.assertEqual([c.kwargs["providers"][0] for c in create.call_args_list], expected)
            return json.loads(manifest.read_text(encoding="utf8"))

        # The first inference fails on GPU 1. Publish only under GPU 0's key.
        fallback = analyze([broken, working], [discrete, integrated])
        self.assertTrue(fallback["backendLabel"].startswith("DirectML"))
        self.assertEqual((fallback["adapterIndex"], fallback["adapterName"]), (0, "Integrated GPU"))
        preferred = analyze([working], [discrete])
        self.assertEqual((preferred["adapterIndex"], preferred["adapterName"]), (1, "Discrete GPU"))
        self.assertNotEqual(preferred["fingerprint"], fallback["fingerprint"])
        self.assertEqual(demucs_onnx.dml_adapter(), "0")  # Auto selection is local to a job.
        only_integrated = analyze([working], [integrated], devices=adapters[:1], cache=False)
        self.assertEqual(only_integrated["adapterIndex"], 0)
        with patch.dict(os.environ, RHINE_DML_ADAPTER="0"):
            self.assertEqual(analyze([], [])["fingerprint"], fallback["fingerprint"])

        unavailable = RuntimeError("initialization failed")
        result = analyze([unavailable, broken, Mock()], [discrete, integrated, cpu], cache=False)
        self.assertEqual(result["backendLabel"], "CPU")
        self.assertNotIn("adapterIndex", result)
        self.assertEqual(analyze([Mock()], [cpu], devices=[], cache=False)["backendLabel"], "CPU")
        with self.assertRaises(demucs_onnx.AcceleratorError):
            analyze([unavailable], device="dml", cache=False)
        create.assert_called_once()
        with patch("rehearsal.polytrack.cli.separate", side_effect=ValueError("bad model")) as split:
            with self.assertRaisesRegex(ValueError, "bad model"):
                analyze([], cache=False)
            split.assert_called_once()

    def test_cache_rebuilds_malformed_or_escaping_manifest_and_exports_on_demand(self):
        with tempfile.TemporaryDirectory() as temp:
            home = Path(temp).resolve()
            root = home / ".rhine-rehearsal" / "sessions"
            src = home / "song.wav"
            sf.write(src, .15 * np.sin(np.arange(22050) * .1), 44100)
            options = dict(mode="vocals", bpm=120, beat=.1)
            request = dict(path=str(src), options=options)
            with patch.object(worker, "cache_dir", return_value=root), \
                    patch("rehearsal.polytrack.cli.trace_voices", return_value=[[(57, .1, .4, 90)]]) as trace:
                manifest = worker.analyze(request, lambda *_: None)
                data = json.loads(manifest.read_text(encoding="utf8"))
                data["tracks"][0]["audio"] = "../../../song.wav"
                for bad in ("{", "{}", json.dumps(data)):
                    manifest.write_text(bad, encoding="utf8")
                    self.assertEqual(worker.analyze(request, lambda *_: None), manifest)
                    self.assertIsNotNone(worker._cached_session(manifest))
                self.assertEqual(trace.call_count, 4)
                staging = root / ".working-local"
                staging.mkdir()
                (staging / ".rhine-temporary").touch()
                options.update(cache=False)
                temporary = worker.analyze(request, lambda *_: None, staging=staging)
                self.assertEqual((staging / "published").read_text(encoding="utf8"), temporary.parent.name)
            html = manifest.parent / "listen.html"
            self.assertFalse(html.exists())
            result = subprocess.run([sys.executable, "-I", "-X", "utf8", "-u", worker.__file__,
                                     "--listen", str(manifest), "Concert"],
                                    env=dict(os.environ, HOME=str(home), USERPROFILE=str(home)),
                                    capture_output=True, encoding="utf8", timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            page = html.read_text(encoding="utf8")
            self.assertTrue(all(x in page for x in ('"title":"Concert"', 'id="reference"', 'id="midi0"', 'id="stem0"')))

    def test_model_and_resolved_device_separate_caches(self):
        with tempfile.TemporaryDirectory() as temp:
            src = Path(temp) / "a.wav"
            src.write_bytes(b"same mix")
            def params(**opts):
                return worker.parameters(dict(path=str(src), options=opts))

            with patch("onnxruntime.get_available_providers",
                       return_value=["DmlExecutionProvider", "CPUExecutionProvider"]):
                first = params()
                self.assertEqual((first.model, first.device), ("demucs", "dml"))
                second = params(model="roformer")
                self.assertEqual(second.device, "dml")
                self.assertNotEqual(worker.fingerprint(first), worker.fingerprint(second))
                self.assertNotEqual(worker.fingerprint(second),
                                    worker.fingerprint(params(model="roformer", device="cpu")))
                self.assertEqual(worker.fingerprint(second),
                                 worker.fingerprint(params(model="roformer", device="dml")))
            with patch("onnxruntime.get_available_providers", return_value=["CPUExecutionProvider"]):
                self.assertEqual(params().device, "cpu")
            for bad in ("unknown", "../../unsafe", None, [], {}):
                with self.subTest(bad=bad), self.assertRaises(ValueError):
                    params(model=bad)
            for mode in ("stems", "vocals"):
                self.assertEqual(params(mode=mode, model="roformer").model, "")

    def test_continuous_uses_selected_separator_and_reports_backend(self):
        with tempfile.TemporaryDirectory() as temp:
            x = np.ones((44100, 2), dtype="f") / 2
            req = dict(path="mix.wav", options=dict(model="roformer", device="dml",
                                                     purpose="continuous", cache=False))
            steps = []
            with patch.object(worker, "cache_dir", return_value=Path(temp)), \
                 patch("rehearsal.polytrack.audio.decode", return_value=x.copy()), \
                 patch("rehearsal.polytrack.audio.separate", return_value=dict(
                     vocals=x.copy(), drums=x*0, other=x*0)) as separate:
                out = worker.analyze(req, lambda step, _: steps.append(step))
            self.assertEqual(separate.call_args.kwargs["model"], "roformer")
            self.assertEqual(separate.call_args.args[1], "dml")
            data = json.loads(out.read_text(encoding="utf8"))
            self.assertEqual((data["model"], data["backendLabel"]), ("roformer", "DirectML"))
            self.assertTrue(all("BS-RoFormer-SW · DirectML" in label for label in steps))

    def test_continuous_outputs_follow_source_samples_without_transcription(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            src = root / "mix.wav"
            rate = 44100
            n = rate * 3 + 37
            t = np.arange(n) / rate
            vocals = np.column_stack([.2*np.sin(2*np.pi*f*t) for f in (220, 330)]).astype("f")
            drums = np.zeros_like(vocals)
            drums[123::rate] = (.5, -.4)
            other = .1 * np.cos(2*np.pi*110*t[:, None]).astype("f") * np.ones_like(vocals)
            sf.write(src, vocals + drums + other, rate, subtype="FLOAT")
            request = dict(path=str(src), options=dict(mode="mix", purpose="continuous", cache=False))
            events = []
            with patch.object(worker, "cache_dir", return_value=root / "sessions"), \
                 patch("rehearsal.polytrack.audio.separate", return_value=dict(
                     vocals=vocals.copy(), drums=drums, other=other.copy())), \
                 patch("rehearsal.polytrack.cli.run", side_effect=AssertionError("full transcription")), \
                 patch.object(worker, "fingerprint", side_effect=AssertionError("persistent cache")):
                target = worker.analyze(request, lambda _, value: events.append(value))
            self.assertEqual(events, sorted(events))
            self.assertRegex(target.parent.name, r"^session-[0-9a-f]{32}$")
            self.assertEqual({p.name for p in target.parent.iterdir()},
                             {"manifest.json", "vocals.wav", "noDrums.wav", ".rhine-temporary"})
            self.assertEqual((target.parent / ".rhine-temporary").stat().st_size, 0)
            data = json.loads(target.read_text(encoding="utf-8"))
            self.assertEqual(data["purpose"], "continuous")
            self.assertFalse(data["cache"])
            self.assertEqual(data["durationMs"], n*1000/rate)
            self.assertEqual(data["startMs"], 0)
            self.assertEqual(data["leadInMs"], 0)
            self.assertEqual(data["vocalState"], "vocals")
            self.assertEqual(worker.guide_for_lyrics(data, None), "")
            for key, expected in (("vocals", vocals), ("noDrums", vocals+other)):
                actual, sample_rate = sf.read(target.parent / data[key])
                self.assertEqual(sample_rate, rate)
                np.testing.assert_allclose(actual, expected, atol=3.e-7)

    def test_continuous_rejects_excerpt_persistent_or_non_mix_requests(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(worker, "cache_dir", return_value=Path(temp)):
            for bad in (dict(start=.1), dict(duration=30), dict(cache=True), dict(mode="vocals"),
                        dict(mode="stems"), dict(purpose="unsupported")):
                opts = dict(purpose="continuous", cache=False)
                opts.update(bad)
                with self.subTest(bad=bad), self.assertRaises(ValueError):
                    worker.analyze(dict(path="ignored", options=opts), lambda *_: None)

    def test_continuous_vocal_evidence_is_independent_of_lyrics(self):
        rate = 2000
        mix = np.ones((60*rate, 2), dtype="f") * .5
        self.assertEqual(worker.continuous_vocal_state(mix, mix*.002, rate), "instrumental")
        voice = np.zeros_like(mix)
        voice[13*rate:13*rate+rate//4] = .055
        self.assertEqual(worker.continuous_vocal_state(mix, voice, rate), "instrumental")
        voice[23*rate:24*rate] = .20
        self.assertEqual(worker.continuous_vocal_state(mix, voice, rate), "uncertain")
        voice[55*rate:58*rate] = .20
        self.assertEqual(worker.continuous_vocal_state(mix, voice, rate), "vocals")

    def test_continuous_interrupted_write_never_publishes_partial_audio(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            request = dict(path="ignored", options=dict(purpose="continuous", cache=False))
            sound = np.zeros((44100, 2), dtype="f")
            with patch.object(worker, "cache_dir", return_value=root), \
                 patch("rehearsal.polytrack.audio.decode", return_value=sound), \
                 patch("rehearsal.polytrack.audio.separate", return_value=dict(
                     vocals=sound.copy(), drums=sound.copy(), other=sound.copy())), \
                 patch.object(sf, "write", side_effect=[None, OSError("disk full")]), self.assertRaises(OSError):
                worker.analyze(request, lambda *_: None)
            self.assertEqual(list(root.iterdir()), [])

    def test_isolated_worker_ignores_player_directory(self):
        with tempfile.TemporaryDirectory() as temp:
            bundle = Path(temp)
            folder = bundle / "rehearsal"
            folder.mkdir(parents=True)
            for name in ("worker.py", "runtime.py", "__init__.py"):
                shutil.copy(Path(worker.__file__).with_name(name), folder)
            with (folder / "runtime.py").open("a", encoding="utf8") as runtime:
                runtime.write("\nimport os\nos.write(1, b'native noise\\n')\n")
            (bundle / "hashlib.py").write_text('raise ImportError("wrong runtime")')
            request = bundle / "request.json"
            for body, job in [('{', ''), ('{}', ''), ('{"job": "isolated", "options": {"mode": "bad"}}', 'isolated')]:
                request.write_text(body)
                result = subprocess.run([sys.executable, "-I", "-X", "utf8", "-u",
                                         str(folder / "worker.py"), str(request)],
                                        cwd=bundle, capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 1)
                self.assertIn("native noise", result.stderr)
                self.assertNotIn("wrong runtime", result.stderr)
                event = json.loads(result.stdout)
                self.assertEqual((event["type"], event["job"]), ("analysis.error", job))

    @unittest.skipUnless(os.getenv("POLYTRACK_TEST_MODEL") == "1", "requires cached HTDemucs")
    def test_embedded_files_run_an_isolated_band_job(self):
        from rehearsal.polytrack.pitch import model_file

        models = model_file(demucs=True).resolve().parent
        with tempfile.TemporaryDirectory() as temp:
            home = Path(temp).resolve()
            # Qt extracts the files into an arbitrary temporary directory.
            bundle = home / "分析 resources"
            bundle.mkdir()
            source = Path(worker.__file__).parent
            for name in ("worker.py", "runtime.py", "__init__.py"):
                shutil.copy(source / name, bundle)
            shutil.copytree(source / "polytrack", bundle / "polytrack", ignore=shutil.ignore_patterns("__pycache__"))
            audio = home / "音轨.wav"
            sf.write(audio, .1 * np.sin(np.arange(44100) * (2 * np.pi * 330 / 44100)), 44100)
            request = home / "request.json"
            request.write_text(json.dumps(dict(job="offline", path=str(audio),
                                               options=dict(device="cpu", purpose="band", cache=False))))
            env = dict(os.environ, POLYTRACK_MODELS=str(models), POLYTRACK_OFFLINE="1",
                       HOME=str(home), USERPROFILE=str(home))
            result = subprocess.run([sys.executable, "-I", "-X", "utf8", "-u",
                                     str(bundle / "worker.py"), str(request)], cwd=bundle, env=env,
                                    capture_output=True, encoding="utf-8", timeout=90)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            events = [json.loads(line) for line in result.stdout.splitlines()]
            self.assertTrue(all(e["v"] == 1 and e["job"] == "offline" for e in events))
            self.assertEqual(events[-1]["type"], "analysis.ready")
            path = Path(events[-1]["manifest"])
            self.assertEqual(path.parent.parent, home / ".rhine-rehearsal" / "sessions")
            manifest = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(manifest["activity"], next(e["activity"] for e in events if "activity" in e))
            self.assertEqual({f.name for f in path.parent.iterdir()}, {"manifest.json", ".rhine-temporary"})

    def test_vocal_evidence_does_not_require_lyrics(self):
        sr = 8000
        t = np.arange(sr * 12) / sr
        mix = np.sin(2 * np.pi * 220 * t)
        notes = [[(50, 8., 10., 75)]]
        self.assertEqual(vocal_state(mix, None, [], sr), "instrumental")
        self.assertEqual(vocal_state(mix, mix * .002, notes, sr), "instrumental")
        self.assertEqual(vocal_state(mix, mix * .3, [], sr), "uncertain")
        stem = mix * .17 * ((t >= 8.) & (t < 10.))
        self.assertEqual(vocal_state(mix, stem, notes, sr), "vocals")
        self.assertEqual(vocal_state(mix, stem, [], sr, isolated=True), "vocals")
        self.assertEqual(vocal_state(mix, mix * 0, [], sr, isolated=True), "instrumental")

    def test_guide_uses_word_offset_and_excerpt_without_storing_text(self):
        tracks = [{"id": "voice_1", "notes": [[60, 0., 1., 80]]},
                  {"id": "voice_2", "notes": [[72, 1., 1.3, 92]]}]
        session = dict(leadId="voice_1", startMs=12000, tracks=tracks)
        self.assertEqual(worker.guide_for_lyrics(session, None), "voice_1")
        self.assertEqual(worker.guide_for_lyrics(session, {"document": None}), "voice_1")
        words = [{"startMs": 13500, "endMs": 13800}]
        lyrics = dict(offsetMs=150, document=dict(offsetMs=350, lines=[dict(words=words)]))
        self.assertEqual(worker.guide_for_lyrics(session, lyrics), "voice_2")
        session["dynamicLead"] = True
        self.assertEqual(worker.guide_for_lyrics(session, lyrics), "voice_1")
        session["leadId"] = ""
        self.assertFalse(worker.guide_for_lyrics(session, lyrics))

    def test_version_hints_are_bounded_and_do_not_silence_real_singing(self):
        for title in ("Moon (Instrumental)", "歌（伴奏版）", "別れ [Off Vocal]", "Home - Inst.",
                      "Moon (Instrumental Ver.)"):
            self.assertTrue(backing_version(title), title)
        for title in ("The Instrumentalist", "My Karaoke Night", "Karaoke Club", "无伴奏合唱", None):
            self.assertFalse(backing_version(title), title)
        sr = 1000
        mix = np.sin(np.arange(10*sr))
        notes = [[(57, 0., 6., 90)]]
        self.assertEqual(guide_state("vocals", mix, mix * .15, notes, sr, backing=True), "accompaniment")
        self.assertEqual(guide_state("vocals", mix, mix * .6, notes, sr, backing=True), "vocals")
        self.assertEqual(guide_state("vocals", mix, mix * .15, notes, sr), "vocals")

    def test_one_soft_attack_versus_brief_singing_on_a_long_track(self):
        sr = 2000
        t = np.arange(sr * 60) / sr
        mix = np.sin(2 * np.pi * 220 * t)
        ghost = mix * .11 * ((t >= 10) & (t < 10.25))
        self.assertEqual(vocal_state(mix, ghost, [], sr), "instrumental")
        notes = [[(57, 33., 36., 85)]]
        phrase = mix * ((t >= 33.) & (t < 36.))
        self.assertEqual(vocal_state(mix, phrase*.5, notes, sr), "vocals")
        self.assertEqual(vocal_state(mix, phrase*.105, notes, sr), "uncertain")

    def test_cache_tracks_timing_and_edition_but_not_lyric_text(self):
        with tempfile.TemporaryDirectory() as temp:
            src = Path(temp) / "song.wav"
            src.write_bytes(b"audio")
            args = worker.parameters(dict(path=str(src), title="Moon"))
            key = worker.fingerprint(args)
            args.title = "Moon (Instrumental)"
            self.assertNotEqual(key, worker.fingerprint(args))
            args.title = "Moon"
            line = dict(startMs=0, endMs=3500, text="original")
            doc = dict(document=dict(lines=[line]))
            ranges = worker.lyric_ranges(doc, 0)
            self.assertNotEqual(key, worker.fingerprint(args, ranges))
            line["text"] = "translation"
            self.assertEqual(ranges, worker.lyric_ranges(doc, 0))
            self.assertNotEqual(ranges, worker.lyric_ranges(doc, 1500))

    def test_backing_and_weak_candidates_are_selectable_but_not_preselected(self):
        with tempfile.TemporaryDirectory() as temp:
            src = Path(temp) / "song.wav"
            sr = 44100
            t = np.arange(sr*3) / sr
            x = np.column_stack([np.sin(2*np.pi*220*t)]*2).astype("f")
            sf.write(src, x, sr)
            request = dict(path=str(src), title="Moon (Instrumental)",
                           options=dict(cache=False, bpm=100))
            with patch.object(worker, "cache_dir", return_value=Path(temp)/"cache"), \
                 patch("rehearsal.polytrack.cli.separate", return_value={"vocals": x*.15}), \
                 patch("rehearsal.polytrack.cli.trace_voices", return_value=[[(57, .1, 2., 80)]]):
                manifest = worker.analyze(request, lambda *_: None)
            data = json.loads(manifest.read_text(encoding="utf-8"))
            self.assertEqual(data["vocalState"], "accompaniment")
            self.assertEqual(data["acousticState"], "vocals")
            self.assertEqual(data["leadId"], "")
            self.assertTrue(data["tracks"][0]["audio"])
            self.assertTrue(data["tracks"][0]["notes"])

    def test_piano_children_share_a_recording(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            (folder / "audio").mkdir()
            (folder / "audio/piano.wav").touch()
            rows = worker.render_tracks(folder, [
                dict(id="piano_high", notes=[[72, 0, .2, 95]], label="高音", ch=0, program=0)
            ], .4)
            self.assertEqual([r["id"] for r in rows], ["piano", "piano_high"])
            self.assertTrue(rows[0]["audio"])
            self.assertEqual(rows[1]["parentId"], rows[0]["id"])
            self.assertEqual(rows[1]["audio"], "")
            self.assertTrue((folder / rows[1]["midi"]).is_file())

    @unittest.skipUnless(os.getenv("POLYTRACK_TEST_MODEL") == "1", "requires Basic Pitch")
    def test_instrumental_import_cache_and_temporary_session(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            t = np.arange(44100) / 44100
            for name, freq in [("violin", 440), ("cello", 110)]:
                sf.write(folder / (name + ".wav"), .25 * np.sin(2 * np.pi * freq * t), 44100)
            options = dict(mode="stems", start=.25, duration=.6, bpm=100)
            request = dict(path=temp, options=options)
            with patch.object(worker, "cache_dir", return_value=folder / "cache"):
                def run():
                    return worker.analyze(request, lambda *_: None)

                manifest = run()
                data = json.loads(manifest.read_text(encoding="utf-8"))
                self.assertEqual(data["vocalState"], "instrumental")
                self.assertEqual(data["leadId"], "")
                self.assertEqual(data["startMs"], 250)
                self.assertEqual([r["id"] for r in data["tracks"]], ["violin", "cello"])
                self.assertFalse((manifest.parent / "listen.html").exists())
                with patch("rehearsal.polytrack.player._render", side_effect=AssertionError("extra render")):
                    worker.export_player(manifest, "Sample")
                html = (manifest.parent / "listen.html").read_text(encoding="utf-8")
                self.assertTrue("Sample" in html and 'id="reference"' in html and 'id="midi0"' in html)
                request["lyrics"] = {"document": {"plainText": "ignored"}}
                with patch("rehearsal.polytrack.cli.run", side_effect=AssertionError("cache missed")):
                    self.assertEqual(run(), manifest)
                options["cache"] = False
                temporary = run()
                self.assertNotEqual(temporary.parent, manifest.parent)
                self.assertTrue((temporary.parent / ".rhine-temporary").is_file())
                self.assertFalse((temporary.parent / "listen.html").exists())
                self.assertFalse(json.loads(temporary.read_text(encoding="utf-8"))["cache"])
