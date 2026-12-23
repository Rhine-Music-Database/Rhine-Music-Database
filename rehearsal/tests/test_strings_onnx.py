import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import numpy as np
import soundfile as sf

from rehearsal.polytrack import strings_onnx as strings
from rehearsal import worker


class IdentitySpectrum:
    def run(self, outputs, inputs):
        x = np.pad(inputs["audio"][0], ((0, 0), (1024, 1024)), mode="reflect")
        frames = np.lib.stride_tricks.sliding_window_view(x, 2048, axis=1)[:, ::512]
        spec = np.fft.rfft(frames * strings.WINDOW).swapaxes(1, 2)
        return [np.stack([spec.real, spec.imag], -1).astype("f")]


class StringTests(unittest.TestCase):
    def test_overlapping_windows_and_short_excerpt(self):
        rng = np.random.default_rng(47)
        for length in (11025, strings.BLOCK, 2 * strings.BLOCK + 7):
            audio = rng.normal(0, .1, (length, 2)).astype("f")
            progress = []
            candidate = strings.extract(audio, audio, "dml", None, progress.append,
                                        session_factory=lambda *_: IdentitySpectrum())
            np.testing.assert_allclose(candidate, audio, atol=2e-6)
            self.assertEqual(progress, sorted(progress))
            self.assertEqual(progress[-1], 1)

    def test_reject_invalid_output_and_anticorrelated_sources(self):
        audio = np.random.default_rng(3).normal(0, .08, (12000, 2)).astype("f")
        candidate = strings.extract(audio, -audio, "cpu", None, session_factory=lambda *_: IdentitySpectrum())
        np.testing.assert_allclose(candidate, 0, atol=1.e-6)
        with self.assertRaises(ValueError):
            strings.project(np.zeros((1, 3)), audio.T)
        with self.assertRaises(ValueError):
            strings.project(np.full((2, 1025, 257, 2), np.nan, "f"), audio.T)

    def test_only_verified_local_weights_and_single_song(self):
        with tempfile.TemporaryDirectory() as temp, patch.dict(os.environ, POLYTRACK_MODELS=temp):
            with self.assertRaises(FileNotFoundError):
                strings.model_path()
            source = Path(temp) / strings.STRINGS_FILE
            source.write_bytes(b"wrong")
            with self.assertRaises(ValueError):
                strings.model_path()

            def args(**settings):
                return worker.parameters(dict(path=str(source), options=settings))

            self.assertNotEqual(worker.fingerprint(args()), worker.fingerprint(args(strings=True)))
            for opts in ({"purpose": "continuous"}, {"mode": "stems"}, {"mode": "vocals"}):
                with self.assertRaises(ValueError):
                    args(strings=True, **opts)
            with self.assertRaises(ValueError):
                args(strings="false")

    def test_seventh_lane_is_a_split_not_an_overlaid_copy(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "song.wav"
            t = np.arange(44100) / 44100
            mono = .1 * np.sin(2 * np.pi * 440 * t)
            wave = np.column_stack((mono, -mono)).astype("f")
            sf.write(path, wave, 44100, subtype="FLOAT")
            request = dict(path=str(path), options=dict(cache=False, device="cpu", bpm=120, strings=True))
            with patch.object(worker, "cache_dir", return_value=path.parent / "sessions"), \
                 patch.object(strings, "model_path", return_value=None), \
                 patch.object(strings, "extract", return_value=wave * .4), \
                 patch("rehearsal.polytrack.cli.separate", return_value={"other": wave.copy()}), \
                 patch("rehearsal.polytrack.instruments.transcribe_parts",
                       return_value={"strings": [(69, 0., .7, 88)]}):
                manifest = worker.analyze(request, lambda *_: None)
            data = json.loads(manifest.read_text(encoding="utf8"))
            self.assertTrue(data["strings"])
            rows = {r["id"]: r for r in data["tracks"]}
            self.assertEqual(set(rows), {"strings", "other"})
            self.assertTrue(rows["strings"]["midi"])
            signals = {key: sf.read(manifest.parent / row["audio"])[0] for key, row in rows.items()}
            np.testing.assert_allclose(signals["strings"], wave * .4, atol=3.e-7)
            np.testing.assert_allclose(sum(signals.values()), wave, atol=3.e-7)
