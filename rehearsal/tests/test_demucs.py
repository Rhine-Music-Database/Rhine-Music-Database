"""Chunking, spectral packing, and a deterministic six-source reference."""

import os
import unittest
from unittest.mock import patch

import numpy as np

from rehearsal.polytrack import demucs_onnx as model
from rehearsal.polytrack.audio import match_mix


class SeparationTests(unittest.TestCase):
    def test_spectral_pair_and_edges(self):
        t = np.arange(model.SEGMENT) / 44100
        audio = np.array([np.sin(440 * 2 * np.pi * t), np.cos(330 * 2 * np.pi * t)], dtype="f")
        packed = model._spectrum(audio)
        self.assertEqual(packed.shape, (1, 4, 2048, 336))
        self.assertEqual(packed.dtype, np.float32)
        # The model omits the Nyquist bin and two outer columns on each side.
        result = model._inverse(packed[0])
        np.testing.assert_allclose(result[:, 4096:-4096], audio[:, 4096:-4096], atol=1.e-6)

    def test_padding_anticancellation_and_progress(self):
        voice = np.random.default_rng(1).normal(size=model.SEGMENT + 17).astype("f")
        stereo = np.column_stack([voice, -voice])
        for x in (stereo, stereo[:7001]):
            progress = []
            with patch.object(model, "_session"), patch.object(
                model, "_predict", side_effect=lambda _, wave, transform: np.repeat(wave[None], 6, axis=0)
            ):
                out = model.separate(x, "cpu", b"", progress.append)
            self.assertEqual(tuple(out), model.SOURCES)
            for result in out.values():
                self.assertTrue(result.flags.c_contiguous)
                np.testing.assert_allclose(result, x, atol=1e-6)
            self.assertEqual(progress, [.5, 1.] if len(x) > model.STRIDE else [1.])

    def test_silence_and_bad_input(self):
        with patch.object(model, "_session") as create:
            results = model.separate(np.zeros((4096, 2), "f"), "cpu", b"")
            self.assertTrue(all(not np.any(v) for v in results.values()))
            create.assert_not_called()
        for x in (np.zeros(20), np.zeros((12, 3)), np.full((10, 2), np.nan)):
            with self.assertRaises(ValueError):
                model.separate(x, "cpu", b"")

    @unittest.skipUnless(os.getenv("POLYTRACK_TEST_MODEL") == "1", "set POLYTRACK_TEST_MODEL=1")
    def test_original_six_source_reference(self):
        from rehearsal.polytrack.audio import separate

        t = np.arange(9 * 44100 + 17) / 44100
        mix = np.column_stack([
            .12 * np.cos(2 * np.pi * 440 * t) + .06 * np.sin(2 * np.pi * 122.6 * t)
            + .004 + .05 * np.sin(2 * np.pi * 110 * t**1.2),
            .14 * np.cos(2 * np.pi * 293.66 * t) + .07 * np.sin(2 * np.pi * 81 * t)
            + .055 * np.sin(2 * np.pi * 665 * t**1.02),
        ])
        mix = (mix + .01 * np.random.default_rng(483).normal(size=mix.shape)).astype("f")
        results = separate(mix, "cpu")
        # Per-channel RMS of the original checkpoint, no shifts, 35% overlap.
        rms = [
            [.00159136, .00150292], [.00028327, .00028670], [.06972571, .08562306],
            [.00004572, .00005026], [.05916131, .06667304], [.00019982, .00020738],
        ]
        for name, expected in zip(model.SOURCES, rms):
            y = results[name]
            self.assertEqual(y.shape, mix.shape)
            self.assertEqual(y.dtype, np.float32)
            np.testing.assert_allclose(np.sqrt((y.astype("d")**2).mean(0)), expected, rtol=.01, atol=1e-6)


class MixConsistencyTests(unittest.TestCase):
    def test_projection_preserves_stereo_and_reconstructs_through_chunk_edges(self):
        sr = 1000
        mix = np.random.default_rng(232).normal(0, .1, (sr * 21 + 1, 2)).astype("f")
        before = mix.copy()
        streams = {"vocals": .2 * mix, "piano": .6 * mix, "other": np.zeros_like(mix)}
        match_mix(mix, streams, sr)
        np.testing.assert_array_equal(before, mix)
        np.testing.assert_allclose(sum(streams.values()), mix, atol=1.e-7)
        np.testing.assert_allclose(streams["vocals"], .22 * mix, atol=1.e-7)
        self.assertFalse(np.any(streams["other"]))

    def test_total_model_dropout_does_not_go_to_a_silent_vocal(self):
        mix = np.array([[.2, .3], [.1, -.3]], dtype="f")
        streams = {k: np.zeros_like(mix) for k in model.SOURCES}
        match_mix(mix, streams)
        np.testing.assert_allclose(streams["other"], mix)
        self.assertFalse(np.any(streams["vocals"]))
