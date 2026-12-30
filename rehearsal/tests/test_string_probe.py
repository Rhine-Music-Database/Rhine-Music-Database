"""Signal-level tests for the offline control experiment. No third-party recordings needed."""

import json
from pathlib import Path
import tempfile
import unittest

import numpy as np
import soundfile as sf

from rehearsal.tools import probe_strings as probe


class StringProbeTests(unittest.TestCase):
    def test_silent_and_short(self):
        for n in (1, probe.HOP - 1, 3 * probe.SIZE):
            signal = np.zeros(n)
            np.testing.assert_array_equal(probe.candidate(signal), signal)
            self.assertEqual(probe.retained(signal), 0)

    def test_steady_tone_survives_across_blocks(self):
        # A plain sine has no string timbre and still passes the mask.
        t = np.arange(probe.RATE * 6 + 27) / probe.RATE
        x = np.sin(2 * np.pi * 440 * t)
        y = probe.candidate(x)
        self.assertEqual(len(x), len(y))
        middle = slice(probe.RATE, -probe.RATE)
        np.testing.assert_allclose(y[middle], x[middle], atol=1e-5)
        self.assertGreater(probe.retained(x), .9)

    def test_session_ignores_lead_in_and_writes_nothing(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "manifest.json").write_text(json.dumps({
                "model": "demucs", "leadInMs": 1000, "durationMs": 1000,
                "tracks": [{"id": "other", "audio": "other.wav"}],
            }), encoding="utf8")
            sf.write(root / "other.wav", np.repeat([.5, 0.], probe.RATE), probe.RATE)
            expected = {p: p.read_bytes() for p in root.iterdir()}
            self.assertEqual(probe.session(root)["retained_energy"], {"other": 0.})
            self.assertEqual(expected, {p: p.read_bytes() for p in root.iterdir()})

    def test_si_sdr_is_scale_invariant(self):
        signal = np.arange(8) - 3.5
        mixture = signal + np.sin(signal)
        self.assertAlmostEqual(probe.sisdr(mixture, signal), probe.sisdr(-.3 * mixture, signal))
