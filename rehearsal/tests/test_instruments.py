"""Deterministic offline tests for timing and polyphonic note decoding."""

import itertools
import os
import unittest
from unittest.mock import patch

import numpy as np

from rehearsal.polytrack.instruments import estimate_tempo, transcribe_parts


class InstrumentTests(unittest.TestCase):
    sr = 16000

    def pulses(self, bpm, duration, mixed=False):
        samples = np.zeros(round(self.sr * duration), dtype=np.float32)
        t = np.arange(round(self.sr * 0.14)) / self.sr
        rng = np.random.default_rng(19)
        for i, onset in enumerate(np.arange(0.114, duration - 0.15, 60 / bpm)):
            j = round(onset * self.sr)
            if mixed and i % 2:
                x = 0.4 * rng.normal(size=t.shape) + 0.35 * np.sin(2 * np.pi * 220 * t)
            else:
                x = np.sin(2 * np.pi * 71 * t)
            samples[j : j + len(t)] = np.exp(-32 * t) * x
        return samples

    def test_tempo_and_phase(self):
        for expected in [89, 117.5, 164]:
            x = self.pulses(expected, 16)
            bpm, beat = estimate_tempo(np.column_stack((x, x)), self.sr)
            self.assertAlmostEqual(bpm, expected, delta=0.15)
            self.assertAlmostEqual(beat, 0.114, delta=0.024)

    def test_drums_distinguish_body_and_attack(self):
        x = self.pulses(120, 4, mixed=True)
        notes = transcribe_parts({"drums": x}, self.sr, 120, 0.114)
        for i, name in enumerate(("kick", "snare")):
            self.assertEqual([n[0] for n in notes[name]], [36 + i * 2] * 4)
            np.testing.assert_allclose(
                [n[1] for n in notes[name]], np.arange(4) + 0.114 + i / 2, atol=0.03
            )

    def test_bass_repeated_note_and_octave(self):
        sequence = [36, 36, 43, 41, 53, 41, 37, 33]
        x = np.zeros(self.sr * 4, dtype=np.float32)
        t = np.arange(round(self.sr * 0.28)) / self.sr
        for i, n in enumerate(sequence):
            j = round((0.114 + i * 0.5) * self.sr)
            f = 440 * 2 ** ((n - 69) / 12)
            x[j : j + len(t)] = 0.25 * np.sin(2 * np.pi * f * t)
        notes = transcribe_parts({"bass": x}, self.sr, 120, 0.114)["bass"]
        self.assertEqual([n[0] for n in notes], sequence)
        np.testing.assert_allclose([n[1] for n in notes], np.arange(8) / 2 + 0.114, atol=0.04)
        self.assertTrue(all(a[2] <= b[1] for a, b in itertools.pairwise(notes)))

    def test_picked_bass_with_louder_upper_harmonics(self):
        # Cross the internal 1,024-frame FFT block boundary in a sounding note.
        sequence = [36, 36, 43, 41, 53, 41, 37, 33]
        x = np.zeros(self.sr * 14, dtype=np.float32)
        t = np.arange(round(self.sr * 0.30)) / self.sr
        starts = 9.114 + np.arange(len(sequence)) / 2
        for pitch, start in zip(sequence, starts):
            j = round(self.sr * start)
            phase = 2 * np.pi * 440 * 2 ** ((pitch - 69) / 12) * t
            amps = (0.66, 0.95, 1, 0.92, 0.75, 0.42)
            wave = sum(a * np.sin(h * phase) for h, a in enumerate(amps, 1))
            x[j : j + len(t)] = 0.2 * wave * np.exp(-1.6 * t)
        notes = transcribe_parts({"bass": x}, self.sr, 120, 0.114)["bass"]
        self.assertEqual([n[0] for n in notes], sequence)
        np.testing.assert_allclose([n[1] for n in notes], starts, atol=0.04)

    @patch("rehearsal.polytrack.instruments.basic")
    def test_polyphony_rearticulation_and_registers(self, model):
        # Isolate the note decoder from the model and network.
        frames = np.zeros((100, 88), dtype=np.float32)
        onsets = np.zeros_like(frames)
        for note in (48, 64, 67):
            frames[10:81, note - 21] = 0.78
            onsets[10, note - 21] = 0.86
        onsets[42, 67 - 21] = 0.8
        model.return_value = np.arange(100) / 100, frames, onsets
        x = np.ones(self.sr, dtype=np.float32) * 0.1
        notes = transcribe_parts({"piano": x, "guitar": x}, self.sr, 128, 0)
        self.assertEqual([n[0] for n in notes["piano_low"]], [48])
        self.assertEqual(sorted(n[0] for n in notes["piano_high"]), [64, 67, 67])
        self.assertEqual(sorted(n[0] for n in notes["guitar"]), [48, 64, 67, 67])
        for lane in notes.values():
            self.assertTrue(all(0 <= a < b <= 1 and 0 < v < 128 for _, a, b, v in lane))

    def test_silence_and_invalid_grid(self):
        z = np.zeros(2 * self.sr, dtype=np.float32)
        self.assertEqual(estimate_tempo(z, self.sr), (120.0, 0.0))
        self.assertEqual(transcribe_parts({"piano": z, "bass": z}, self.sr, 110, 0), {})
        with self.assertRaises(ValueError):
            transcribe_parts({}, self.sr, 0, 0)

    @patch("rehearsal.polytrack.instruments._poly")
    def test_primary_instrument_keeps_notes_through_short_separation_dropouts(self, decoder):
        t = np.arange(4 * self.sr) / self.sr
        piano = np.sin(2 * np.pi * 440 * t).astype("f")
        mix = piano.copy()
        piano[self.sr : self.sr + self.sr // 5] *= .03
        decoder.return_value = [(69, 1.02, 1.15, 80)]
        parts = transcribe_parts({"piano": piano}, self.sr, 120, 0, mix=mix)
        self.assertEqual([n[0] for n in parts["piano_high"]], [69])

    @patch("rehearsal.polytrack.instruments._poly")
    def test_mixed_track_rejects_bleed_but_keeps_quiet_independent_pitch(self, decoder):
        t = np.arange(self.sr) / self.sr
        piano = np.sin(2 * np.pi * 440 * t).astype("f")
        guitar = 0.05 * piano + 0.04 * np.sin(2 * np.pi * 659.25 * t).astype("f")
        stems = {"piano": piano, "guitar": guitar}
        before = guitar.copy()
        a, e = (69, 0.1, 0.9, 80), (76, 0.1, 0.9, 80)
        decoder.side_effect = [[a], [a, e], [a], [a, e]]
        filtered = transcribe_parts(stems, self.sr, 120, 0, mix=piano + guitar)
        self.assertEqual([n[0] for n in filtered["guitar"]], [76])
        self.assertEqual([n[0] for n in filtered["piano_high"]], [69])
        # User-provided stems retain the existing independent decoding contract.
        original = transcribe_parts(stems, self.sr, 120, 0)
        self.assertEqual(sorted(n[0] for n in original["guitar"]), [69, 76])
        np.testing.assert_array_equal(guitar, before)

    @patch("rehearsal.polytrack.instruments._poly")
    def test_unison_and_short_quiet_solo_survive(self, decoder):
        t = np.arange(self.sr * 2 + 7) / self.sr
        x = np.sin(2 * np.pi * 440 * t).astype("f")
        stereo = np.column_stack((x, -x))
        piano = stereo.copy()
        guitar = 0.01 * stereo
        guitar[: self.sr // 2] = 0.6 * stereo[: self.sr // 2]
        piano[3 * self.sr // 2 :] = 0
        decoder.return_value = [
            (69, 0.05, 0.4, 64),  # real unison
            (69, 0.6, 1.2, 70),  # leakage
            (69, 1.6, 2, 65),  # a quiet solo in the tail
        ]
        notes = transcribe_parts(
            {"piano": piano, "guitar": guitar}, self.sr, 120, 0, mix=piano + guitar
        )
        self.assertEqual([n[3] for n in notes["guitar"]], [64, 65])
        self.assertEqual([n[3] for n in notes["piano_high"]], [64, 70])

    @patch("rehearsal.polytrack.instruments._bass")
    def test_sub_bass_rejects_rumble_but_retains_periodic_low_b(self, decoder):
        t = np.arange(self.sr) / self.sr
        bass = 0.04 * np.sin(2 * np.pi * 30.87 * t)
        bass[: self.sr // 2] = np.random.default_rng(12).normal(0, 0.04, self.sr // 2)
        mix = np.sin(2 * np.pi * 440 * t) + bass
        decoder.return_value = [(23, 0, 0.45, 80), (23, 0.55, 1.0, 90)]
        notes = transcribe_parts({"bass": bass}, self.sr, 120, 0, mix=mix)
        self.assertEqual([n[3] for n in notes["bass"]], [90])

    @patch("rehearsal.polytrack.instruments._drums")
    def test_drum_gate_keeps_short_attacks_in_low_level_stem(self, decoder):
        drums = np.full(self.sr, 0.02, dtype="f")
        drums[self.sr // 2 : self.sr // 2 + self.sr // 100] = 0.4
        decoder.return_value = {"kick": [(36, 0.2, 0.3, 100), (36, 0.5, 0.6, 95)]}
        notes = transcribe_parts({"drums": drums}, self.sr, 120, 0, mix=drums + 1)
        self.assertEqual([n[3] for n in notes["kick"]], [95])

    @unittest.skipUnless(
        os.environ.get("POLYTRACK_TEST_MODEL") == "1", "Set POLYTRACK_TEST_MODEL=1 to run inference"
    )
    def test_model_decodes_independent_line_at_same_level_as_rejected_copy(self):
        sr = 44100
        t = np.arange(sr // 2) / sr

        def render(pitches, decay):
            envelope = 0.22 * np.exp(-decay * t) * np.minimum(1, t * 500)
            result = []
            for pitch in pitches:
                phase = 2 * np.pi * 440 * 2 ** ((pitch - 69) / 12) * t
                wave = np.sin(phase) + 0.2 * np.sin(2 * phase) + 0.15 * np.sin(3 * phase)
                result.append(wave * envelope)
            return np.concatenate(result).astype("f")

        melody = [64, 67, 72, 70] * 2
        harmony = [55, 57, 58, 60] * 2
        main = render(melody, 5)

        def predicted(stem, *, mixed=True):
            mix = main + stem if mixed else None
            parts = transcribe_parts({"guitar": stem}, sr, 120, 0, mix=mix)
            return [n[0] for n in parts.get("guitar", [])]

        self.assertEqual(predicted(0.04 * main, mixed=False), melody)
        self.assertEqual(predicted(0.04 * main), [])
        self.assertEqual(predicted(0.04 * render(harmony, 3)), harmony)
        self.assertEqual(predicted(0.6 * main), melody)
