"""Synthetic reference scores, including pickups, changes and negative controls."""

import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import mido
import numpy as np
import soundfile as sf

from rehearsal.polytrack.chords import estimate_chords
from rehearsal.polytrack.player import _synthesize
from rehearsal import worker


def progression(shapes, length=2., start=0.):
    return [(pitch, start + bar * length, start + (bar + .96) * length, 95)
            for bar, notes in enumerate(shapes) for pitch in notes]


class ChordTests(unittest.TestCase):
    def test_inversions_seventh_and_light_passing_note(self):
        notes = progression([(64, 67, 72), (55, 59, 62, 65), (57, 60, 64, 67), (53, 57, 60, 64)])
        notes.append((66, .8, .92, 42))
        parts = dict(piano_high=notes, bass=progression([(40,), (31,), (33,), (29,)]))
        chords = estimate_chords(parts, 120, 0, 8)
        self.assertEqual([c["label"] for c in chords], ["C", "G7", "Am7", "Fmaj7"])
        self.assertEqual([c["bar"] for c in chords], [1, 2, 3, 4])
        self.assertTrue(all(0 < c["confidence"] <= 1 for c in chords))

    def test_pickup_and_downbeat_in_middle_of_excerpt(self):
        notes = progression([(60, 64, 67), (55, 59, 62), (57, 60, 64), (53, 57, 60)], start=1.15)
        chords = estimate_chords({"guitar": notes}, 120, .15, 8.75)
        self.assertEqual([(c["label"], c["startMs"], c["bar"]) for c in chords], [
            ("N.C.", 0, 0), ("C", 1150, 1), ("G", 3150, 2), ("Am", 5150, 3), ("F", 7150, 4)])
        self.assertEqual(chords[-1]["endMs"], 8750)
        self.assertTrue(all(l["endMs"] == r["startMs"] for l, r in zip(chords, chords[1:])))

    def test_midbar_change_and_static_repeat(self):
        notes = progression([(60, 64, 67), (53, 57, 60)], length=1.)
        chords = estimate_chords({"piano": notes}, 120, 0, 2.)
        self.assertEqual([(c["bar"], c["label"], c["endMs"]) for c in chords],
                         [(1, "C", 1000), (1, "F", 2000)])
        notes = progression([(60, 64, 67)] * 4)
        self.assertEqual(len(estimate_chords({"piano": notes}, 120, 0, 8)), 4)

    def test_spectral_evidence_without_transcription(self):
        notes = progression([(60, 64, 67), (55, 59, 62), (57, 60, 64), (53, 57, 60)])
        wave = _synthesize(dict(ch=0, program=0, notes=notes), 44100, 44100 * 8)
        stereo = np.column_stack([wave, -wave])
        chords = estimate_chords({}, 120, 0, 8, stems={"piano": stereo})
        self.assertEqual([c["label"] for c in chords], ["C", "G", "Am", "F"])

    def test_no_harmony_from_a_scale_voice_percussion_or_noise(self):
        notes = progression([(60,), (62,), (64,), (67,)], length=.5)
        for name in ("piano", "voice_1", "bass", "kick", "snare"):
            self.assertEqual(estimate_chords({name: notes}, 120, 0, 2), [])
        for wave in (np.zeros(44100 * 6), np.random.default_rng(4).normal(0, .1, 44100 * 6)):
            self.assertEqual(estimate_chords({}, 120, 0, 6, stems={"other": wave.astype("f")}), [])
        for bpm in (0, float("inf"), -90):
            with self.assertRaises(ValueError):
                estimate_chords({}, bpm, 0, 1)

    def test_worker_export_same_timing_and_no_duplicate_offset(self):
        notes = progression([(60, 64, 67), (57, 60, 64)], start=.25)
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            wave = _synthesize(dict(ch=0, program=0, notes=notes), 44100, 44100 * 5)
            sf.write(folder / "piano.wav", np.pad(wave, (44100, 0)), 44100)
            request = dict(path=temp, options=dict(mode="stems", start=1, duration=4.25,
                                                   bpm=120, beat=.25, cache=False))
            with patch.object(worker, "cache_dir", return_value=folder / "sessions"), \
                 patch("rehearsal.polytrack.instruments.transcribe_parts", return_value={"piano_high": notes}):
                manifest = worker.analyze(request, lambda *_: None)
            info = json.loads(manifest.read_text(encoding="utf-8"))
            summary = json.loads((manifest.parent / "summary.json").read_text(encoding="utf-8"))
            self.assertEqual(info["chords"], summary["chords"])
            self.assertEqual(info["startMs"], 1000)
            self.assertEqual(info["leadInMs"], 250)
            self.assertEqual([(r["label"], r["startMs"]) for r in info["chords"] if r["bar"]],
                             [("C", 250), ("Am", 2250)])
            t, markers = 0., {}
            for message in mido.MidiFile(manifest.parent / "arrangement.mid"):
                t += message.time
                if message.type == "marker":
                    markers[message.text] = round(t, 4)
            self.assertEqual([markers[k] for k in ("Source start", "C", "Am")], [.25, .5, 2.5])
