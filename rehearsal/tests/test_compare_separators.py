"""Exercise the local comparison without downloading any candidate weights."""

import unittest
from unittest.mock import patch

import numpy as np

from rehearsal.tools import compare_separators as bench


class SeparatorComparison(unittest.TestCase):
    def test_roformer_reuses_the_production_separator(self):
        mix = np.ones((4096, 2), dtype="f")
        with patch.object(bench.roformer, "separate") as separate:
            bench.candidate(mix, "roformer", "model.onnx", device="dml")
        separate.assert_called_once_with(mix, "dml", "model.onnx", None, session_factory=bench._session)

    def test_stereo_spectra_round_trip_through_both_layouts(self):
        for name in ("scnet", "large", "roformer"):
            with self.subTest(name=name):
                wave = np.random.default_rng(2).normal(size=(2, bench.CHUNK[name])).astype("f")
                spec = bench.stft(wave, name)
                self.assertEqual(spec.shape, (2, 1025, 345) if name == "roformer" else (2, 2049, 476))
                np.testing.assert_allclose(bench.istft(spec, name), wave, atol=1.e-6)

    def test_order_and_overlap_on_partial_last_chunk(self):
        class PerStemGain:
            @staticmethod
            def run(outputs, inputs):
                if outputs == ["out_spec_real", "out_spec_imag"]:
                    gains = np.arange(1, 7, dtype="f")[None, :, None, None, None]
                    return [inputs[k][:, None] * gains for k in ("spec_real", "spec_imag")]
                key = "spec" if outputs == ["out"] else "mix_spec"
                return [np.concatenate([inputs[key] * gain for gain in range(1, 5)], axis=1)]

        with patch.object(bench, "_session", return_value=PerStemGain()):
            for model in ("scnet", "large", "roformer"):
                n = bench.CHUNK[model] + 87
                x = np.random.default_rng(3).uniform(-1, 1, size=(n, 2)).astype("f")
                out = bench.candidate(x, model, None)
                expected = x if model == "roformer" else x - x.mean(axis=1).mean()
                self.assertEqual(tuple(out), bench.STEMS[model])
                self.assertEqual(bench.STEMS[model].index("vocals"), 3)
                self.assertEqual(bench.STEMS[model].index("drums"), int(model == "roformer"))
                for gain, wave in enumerate(out.values(), 1):
                    np.testing.assert_allclose(wave / gain, expected, atol=1.e-6)

    def test_scale_invariance_and_invalid_references(self):
        ref = np.random.default_rng(7).normal(size=(512, 2))
        estimate = ref + .1 * ref[::-1]
        self.assertEqual(bench.si_sdr(estimate, ref), bench.si_sdr(estimate * 2 + 3, ref))
        self.assertIsNone(bench.si_sdr(estimate, np.zeros_like(ref)))
        with self.assertRaises(ValueError):
            bench.si_sdr(estimate, ref[:-1])

    def test_negative_offset_is_applied_after_resampling(self):
        data = np.arange(3 * bench.RATE)
        with patch.object(bench, "decode", return_value=data) as decode:
            clip = bench.aligned_reference("instrumental", 82, -16049, 2)
            decode.assert_called_once_with("instrumental", 81, 3)
        start = bench.RATE - 16049
        np.testing.assert_array_equal(clip, data[start:start + 2 * bench.RATE])
