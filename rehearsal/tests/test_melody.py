import unittest

from rehearsal.polytrack.melody import arrange_lead


class MelodyTests(unittest.TestCase):
    def test_empty_and_single_voice(self):
        self.assertEqual(arrange_lead([]), ([], None))
        self.assertEqual(arrange_lead([[], []]), ([[], []], 0))
        solo = [[(59, 0.5, 1.0, 76)]]
        self.assertEqual(arrange_lead(solo), (solo, 0))
        with self.assertRaises(ValueError):
            arrange_lead(solo, lead_index=1)

    def test_handoff_keeps_id_and_real_harmony(self):
        high = [(70, 0.75, 1.0, 80), (72, 1.0, 1.5, 85)]
        low = [(68, 0.0, 0.75, 80), (66, 1.5, 2.5, 80)]
        backing = [(53, 0.2, 2.2, 58)]
        result, lead = arrange_lead([high, low, backing])
        self.assertEqual(lead, 1)
        self.assertEqual(result, [[], low[:1] + high + low[1:], backing])
        self.assertEqual(len(low), 2)
        self.assertEqual(len(high), 2)

    def test_midi_and_audio_follow_the_same_nonfirst_guide(self):
        import numpy as np
        from rehearsal.polytrack.export import make_tracks
        from rehearsal.polytrack.vocals import split_audio

        rows = [[(76, 0.5, 0.95, 82)], [(69, 0.0, 0.5, 79)], [(55, 1.05, 1.7, 79)]]
        result, lead = arrange_lead(rows, 1)
        tracks = make_tracks(result, {}, 2.0, lead_index=lead)
        guide = next(row for row in tracks if row["id"] == "voice_2")
        self.assertEqual(guide["notes"], rows[1] + rows[0] + rows[2])
        self.assertIn("旋律", guide["label"])
        sr = 8000
        mixed = np.random.default_rng(23).normal(size=(2 * sr, 2)).astype("f")
        parts = split_audio(mixed, sr, result, lead_index=lead)
        np.testing.assert_allclose(parts[lead], mixed, atol=2.0e-6)
        self.assertFalse(np.any(parts[0]))
        self.assertFalse(np.any(parts[2]))

    def test_short_detection_and_held_backing_do_not_fill_breath(self):
        guide = [(63, 0.0, 0.75, 85), (64, 1.05, 2.0, 85)]
        harmony = [(70, 0.0, 2.0, 78)]
        noise = [(49, 0.8, 0.88, 89)]
        rows = [guide, harmony, noise]
        self.assertEqual(arrange_lead(rows, lead_index=0), (rows, 0))

    def test_pitch_continuity_when_two_sources_might_take_over(self):
        guide = [(63, 0.0, 0.6, 77), (67, 1.5, 2.4, 77)]
        high = [(80, 0.6, 1.5, 75)]
        close = [(65, 0.6, 1.5, 75)]
        result, _ = arrange_lead([high, close, guide])
        self.assertEqual(result, [high, [], guide[:1] + close + guide[1:]])

    def test_primary_can_change_guide_but_cannot_invent_a_note(self):
        guide = [(62, 0.0, 1.0, 78), (62, 1.0, 3.0, 78), (62, 3.0, 4.0, 78)]
        middle = [(65, 1.0, 3.0, 83)]
        primary = [guide[0], *middle, guide[-1], (71, 5.0, 6.0, 85)]
        result, lead = arrange_lead([middle, guide], 1, primary=primary)
        self.assertEqual(lead, 1)
        self.assertEqual(result, [[guide[1]], guide[:1] + middle + guide[2:]])

    def test_quick_changes_do_not_chop_an_ongoing_phrase(self):
        rows = [[(65, 0.0, 2.0, 78)], [(71, 0.0, 2.0, 78)]]
        primary = [(71 if i % 2 else 65, i / 10, (i + 1) / 10, 88) for i in range(20)]
        self.assertEqual(arrange_lead(rows, primary=primary), (rows, 0))

    def test_handoff_does_not_retrigger_a_sustained_harmony(self):
        held = [(51, 0.0, 3.0, 62)]
        first = [(68, 0.0, 1.5, 87)]
        second = [(70, 1.5, 3.0, 85)]
        result, _ = arrange_lead([held, first, second], 0, primary=first + second)
        self.assertEqual(result, [first + second, held, []])

    def test_every_pitch_and_velocity_is_present_once_at_all_times(self):
        rows = [
            [(60, 0.0, 0.9, 71), (62, 0.9, 1.3, 73), (61, 2.1, 3.0, 69)],
            [(68, 0.7, 1.0, 81), (68, 1.0, 2.2, 90), (72, 2.8, 3.4, 78)],
            [(55, 0.0, 2.3, 69), (53, 2.3, 3.3, 71)],
        ]
        result, _ = arrange_lead(rows, 0, primary=rows[1])
        self.assertEqual(len(result), len(rows))
        for row in result:
            self.assertTrue(all(a < b for _, a, b, _ in row))
            self.assertTrue(all(a[2] <= b[1] for a, b in zip(row, row[1:])))

        def active(lines, t):
            return sorted((p, v) for row in lines for p, a, b, v in row if a <= t < b)

        for edge in {t for row in rows for _, a, b, _ in row for t in (a, b)}:
            self.assertEqual(active(rows, edge), active(result, edge))
