import contextlib
import hashlib
import io
import json
import os
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

import mido
import numpy as np
import soundfile as sf

from rehearsal.tools.evaluate import scores
from rehearsal.tools.synthetic import synth
from rehearsal.polytrack import audio, pitch, player
from rehearsal.polytrack.cli import main
from rehearsal.polytrack.export import make_tracks, write_midis
from rehearsal.polytrack.lines import order_lines
from rehearsal.polytrack.pitch import model_file
from rehearsal.polytrack.vocals import split_audio, trace_voices


class PipelineTests(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.root = Path(t.name)

    def test_pitch_and_assignment_are_distinct_metrics(self):
        ref = np.array([[55, 64], [57, 62]])
        hyp = np.array([[55, 64], [62, 57]])
        self.assertEqual(scores(ref, hyp)["set_f1"], 1.0)
        self.assertEqual(scores(ref, hyp)["line_f1"], 0.5)

    def test_recover_swapped_registers_and_gaps(self):
        lines = [
            [(72, 0.0, 0.5, 70), (59, 0.5, 1.0, 75), (76, 1.0, 1.5, 70)],
            [(60, 0.0, 0.5, 90), (74, 0.5, 1.0, 72)],
        ]
        ordered = order_lines(lines, 150, 0.01)
        self.assertEqual([[n[0] for n in row] for row in ordered], [[72, 74, 76], [60, 59]])

    def test_masks_are_additive_and_finite_at_chunk_edges(self):
        sr = 16000
        rng = np.random.default_rng(873)
        x = rng.normal(0, 0.1, (sr * 4 + 1, 2)).astype("f")
        y = split_audio(x, sr, [[(69, 0.2, 3.88, 90)], [(62, 0, 2.0, 90)]])
        np.testing.assert_allclose(sum(y), x, atol=4e-6)
        self.assertGreater(np.std(y[1][:sr]), 0.01)

    def test_stereo_unison_and_invalid_voice_limit(self):
        x = np.zeros((22050, 2), "f")
        self.assertFalse(trace_voices(x, 22050))
        with self.assertRaises(ValueError):
            trace_voices(x, 22050, 0)

    def test_model_offline_and_integrity(self):
        with patch.dict(os.environ, POLYTRACK_MODELS=str(self.root), POLYTRACK_OFFLINE="1"):
            with self.assertRaises(FileNotFoundError):
                model_file()
            (self.root / "nmp.onnx").write_bytes(b"wrong")
            with self.assertRaises(ValueError):
                model_file()

    def test_demucs_reports_throttled_bytes_even_before_a_full_block(self):
        class SlowResponse(io.BytesIO):
            def read1(self, size):
                clock.monotonic.return_value = self.tell() * .125
                return self.read(1)

        events = []
        data = b"test"
        with patch.dict(os.environ, POLYTRACK_MODELS=str(self.root), POLYTRACK_OFFLINE="0"), \
                patch.object(pitch, "DEMUCS_SHA", hashlib.sha256(data).hexdigest()), \
                patch.object(pitch, "DEMUCS_SIZE", len(data)), patch.object(pitch, "time") as clock, \
                patch("urllib.request.urlopen", return_value=SlowResponse(data)) as download:
            path = model_file(True, on_download=events.append)
            self.assertEqual(model_file(True, on_download=events.append), path)
            download.assert_called_once()
        self.assertEqual(events, [dict(received=n, total=4) for n in (0, 1, 3, 4)])

    def test_damaged_model_replaced_only_after_complete_verified_download(self):
        data = b"model"
        wheel = io.BytesIO()
        with zipfile.ZipFile(wheel, "w") as archive:
            archive.writestr("basic_pitch/saved_models/icassp_2022/nmp.onnx", data)
        target = self.root / "nmp.onnx"
        target.write_bytes(b"damaged")
        responses = [io.BytesIO(b"bad wheel"), io.BytesIO(wheel.getvalue()), io.BytesIO(wheel.getvalue())]
        size = len(wheel.getvalue())
        with patch.dict(os.environ, POLYTRACK_MODELS=str(self.root), POLYTRACK_OFFLINE="0"), \
                patch.object(pitch, "MODEL_SHA", hashlib.sha256(data).hexdigest()), \
                patch.object(pitch, "WHEEL_SHA", hashlib.sha256(wheel.getvalue()).hexdigest()), \
                patch.object(pitch, "WHEEL_SIZE", size), \
                patch("urllib.request.urlopen", side_effect=responses) as download:
            with self.assertRaisesRegex(ValueError, "checksum"):
                model_file()
            with patch.object(Path, "replace", side_effect=OSError("disk full")), self.assertRaises(OSError):
                model_file()
            self.assertEqual(list(self.root.iterdir()), [target])
            self.assertEqual(target.read_bytes(), b"damaged")
            events = []
            with patch("onnxruntime.InferenceSession"), \
                    pitch.pitch_stage(lambda s, p, **kw: events.append((s, p, kw)), "转写乐器与旋律", .60):
                pitch._net.__wrapped__()  # Do not cache the mocked ONNX session.
            self.assertEqual(events, [
                ("转写乐器与旋律", .60, {}),
                ("下载音高模型", .60, {"download": dict(received=0, total=size)}),
                ("下载音高模型", .60, {"download": dict(received=size, total=size)}),
                ("转写乐器与旋律", .60, {}),
            ])
            self.assertEqual(target.read_bytes(), data)
            self.assertEqual(model_file(), target)
            self.assertEqual(download.call_count, 3)

    def test_ffmpeg_failures_hide_paths_and_limit_decode_and_export(self):
        private = self.root / "private.aac"
        private.write_bytes(b"bad audio")
        errors = [subprocess.CalledProcessError(1, ["ffmpeg", str(private)]),
                  subprocess.TimeoutExpired(["ffmpeg", str(private)], 300)]
        with patch.object(audio, "ffmpeg", return_value="ffmpeg"), \
                patch("subprocess.run", side_effect=errors) as run:
            with self.assertRaisesRegex(RuntimeError, "FFmpeg") as decode:
                audio.decode(private)
            with patch.object(sf, "write", side_effect=RuntimeError()), \
                    self.assertRaisesRegex(RuntimeError, "超时") as export:
                player._mp3(np.zeros(32), 44100)
            for error in (decode, export):
                self.assertNotIn(str(private), str(error.exception))
            for call in run.call_args_list:
                self.assertGreater(call.kwargs["timeout"], 0)
                self.assertEqual(call.kwargs["creationflags"], getattr(subprocess, "CREATE_NO_WINDOW", 0))

    def test_short_notes_and_reattacks_at_minimum_tempo(self):
        notes = [(60, .0035, .0086, 90), (60, .0088, .014, 92), (64, .010, .022, 81), (64, .022, .0275, 84)]
        tracks = make_tracks([notes], {}, .0275)
        write_midis(self.root, tracks, 10, .0275, 0)
        track = mido.MidiFile(self.root / "arrangement.mid").tracks[1]
        self.assertEqual([(e.note, e.velocity) for e in track if e.type == "note_on"], [(60, 92), (64, 81), (64, 84)])
        self.assertTrue(all(e.time > 0 for e in track if e.type == "note_off"))
        self.assertEqual(sum(e.time for e in track), 4)

    def test_midi_timing_channels_and_duplicate_keys(self):
        events = [(60, 0.15, 0.6, 90), (60, 0.15, 0.5, 80), (60, 0.51, 0.65, 77)]
        tracks = make_tracks([events, [(64, 0.15, 0.6, 80)]], {"kick": [(36, 0.4, 0.5, 100)]}, 0.9)
        write_midis(self.root, tracks, 125, 0.9, 0.127)
        m = mido.MidiFile(self.root / "arrangement.mid")
        self.assertEqual(len(m.tracks), 4)
        self.assertAlmostEqual(m.length, 1.027, places=3)
        self.assertEqual([e.channel for e in m.tracks[-1] if e.type == "note_on"], [9])
        self.assertEqual(len(tracks[0]["notes"]), 2)
        self.assertAlmostEqual(next(e.time for e in m if e.type == "note_on"), 0.15, places=3)
        self.assertEqual(len(list((self.root / "parts").glob("*.mid"))), 3)

    def test_cli_does_not_overwrite_or_publish_partial_results(self):
        source = self.root / "quiet.wav"
        sf.write(source, np.zeros(44100), 44100)
        dest = self.root / "output"
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):
                main([str(source), "--vocals-only", "-o", str(dest)])
            self.assertFalse(dest.exists())
            dest.mkdir()
            (dest / "test").write_text("intact")
            with self.assertRaises(SystemExit):
                main([str(source), "--vocals-only", "-o", str(dest)])
        self.assertEqual((dest / "test").read_text(), "intact")

    @unittest.skipUnless(
        os.environ.get("POLYTRACK_TEST_MODEL") == "1", "Set POLYTRACK_TEST_MODEL=1 to run inference"
    )
    def test_auto_voice_count_and_export(self):
        t, y, _ = synth(
            [
                (69, 71, 72, 74, 76, 74, 72, 71),
                (64, 67, 67, 69, 67, 65, 64, 62),
                (60, 62, 64, 65, 60, 62, 60, 59),
                (45, 43, 48, 50, 48, 46, 45, 43),
            ]
        )
        for i in (1, 2, 3, 4):
            source = self.root / "mix.wav"
            sf.write(source, y[:i].sum(0), 22050)
            dest = self.root / f"result-{i}"
            with contextlib.redirect_stdout(io.StringIO()):
                main([str(source), "--vocals-only", "--bpm", "125", "-o", str(dest)])
            meta = json.loads((dest / "summary.json").read_text())
            self.assertEqual(meta["voices"], i)
            self.assertEqual(len(list((dest / "audio").glob("voice_*.wav"))), i)
            self.assertEqual(len(mido.MidiFile(dest / "arrangement.mid").tracks), i + 1)
            for s in range(i):
                got = sf.info(dest / "audio" / f"voice_{s + 1}.wav")
                self.assertEqual(got.frames, len(t) * 2)
