"""MIDI audition format shared with the RHINE PCM reader."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
import soundfile as sf

from rehearsal.polytrack.audio import RATE
from rehearsal.polytrack.player import _level
from rehearsal.worker import render_tracks


class PreviewTest(unittest.TestCase):
    def test_mono_preview_preserves_both_channels_and_full_timing(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            (folder / "audio").mkdir()
            stem = folder / "audio/guitar.wav"
            samples = np.zeros(RATE, dtype="float32")
            samples[300:20000] = np.sin(np.arange(19700) * .05)
            sf.write(stem, np.column_stack((samples, -samples)), RATE, subtype="PCM_24")
            original = stem.read_bytes()
            track = dict(id="guitar", ch=0, program=25, label="Guitar", notes=[[60, .01, .4, 90]])
            with patch("rehearsal.polytrack.player._render", return_value=samples.copy()):
                row, = render_tracks(folder, [track], 1.0)
            self.assertEqual((folder / row["audio"]).read_bytes(), original)
            preview = folder / row["midi"]
            self.assertEqual(sf.info(preview).subtype, "PCM_16")
            mono, sr = sf.read(preview, dtype="int16")
            self.assertEqual((sr, mono.shape), (RATE, (RATE,)))

            # Match the old dual-mono renderer after quantization, including silence.
            legacy = folder / "legacy.wav"
            samples *= min(.085 / _level(samples, RATE), .95 / np.max(abs(samples)))
            sf.write(legacy, np.column_stack((samples, samples)), RATE, subtype="PCM_16")
            stereo, _ = sf.read(legacy, dtype="int16")
            np.testing.assert_array_equal(np.column_stack((mono, mono)), stereo)
            self.assertEqual(legacy.stat().st_size - preview.stat().st_size, RATE * 2)
