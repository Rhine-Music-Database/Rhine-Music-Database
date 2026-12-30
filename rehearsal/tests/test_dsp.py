"""Reference values for the exact DSP settings used in transcription."""

import unittest

import numpy as np

from rehearsal.polytrack import dsp


class SignalTests(unittest.TestCase):
    def test_reflected_and_periodic_edges(self):
        x = np.array([1., 2., 3., 10., 10., .25, .5])
        np.testing.assert_allclose(
            dsp.gaussian(x, .95),
            [1.41130729, 2.34343057, 4.66298669, 7.44388047, 6.84036058, 3.12959099, .91844341],
        )
        np.testing.assert_allclose(
            dsp.gaussian(x, .95, mode="wrap"),
            [1.23060304, 2.31593083, 4.66144831, 7.44388047, 6.84189896, 3.15709073, 1.09914766],
        )
        np.testing.assert_array_equal(dsp.median(x, 5), [2, 2, 3, 3, 3, .5, .5])
        np.testing.assert_array_equal(dsp.maximum(x, 3), [2, 3, 10, 10, 10, 10, .5])
        np.testing.assert_allclose(dsp.running_mean(x, 5), [1.8, 3.4, 5.2, 5.05, 4.75, 4.25, 2.3])

    def test_plateaus_minimum_distance_and_prominence(self):
        def peaks(values):
            return dsp.peaks(values, height=1.5, prominence=1.5, distance=3)

        np.testing.assert_array_equal(peaks([0, 3, 3, 3, 0, 0, 2, 1, 1, 4, 0, 1]), [2, 9])
        np.testing.assert_array_equal(peaks([0, 1, 0, 3, 2, 4, 4, 4, 2, 3, 3, 1, 7, 6, 0, 1]), [6, 12])
        self.assertFalse(len(peaks([5, 5, 1, 1, 4, 4])))

    def test_centered_stereo_and_partial_hops(self):
        rng = np.random.default_rng(87)
        for width in (256, 2048, 4096):
            for length in (width, width * 5 + 13):
                x = rng.normal(size=(2, length)).astype("f")
                f, t, z = dsp.stft(x, 44100, width)
                self.assertEqual(z.shape, (2, len(f), len(t)))
                self.assertEqual(z.dtype, np.complex64)
                self.assertEqual(f[-1], 22050)
                self.assertAlmostEqual(t[1], width / (4 * 44100))
                rebuilt = dsp.istft(z)
                self.assertEqual(rebuilt.dtype, np.float32)
                np.testing.assert_allclose(rebuilt[:, :length], x, atol=1.5e-6)

    def test_smooth_fft_grid(self):
        self.assertEqual(dsp.fast_length(65536), 65536)
        self.assertEqual(dsp.fast_length(65537), 65610)
        with self.assertRaises(ValueError):
            dsp.fast_length(0)
