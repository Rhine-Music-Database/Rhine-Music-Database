"""Anonymous, isolated-instrument MIDI round trip. Requires pretty_midi and tinysoundfont.

Pass local constant-tempo scores with GM bass and drums, one path per argument.
Fixed excerpt [15, 35) seconds. Only onsets inside the window are rendered.
Every drum pitch counts in the strict score, including unsupported percussion.
Tempo and phase are estimated on the rendered drum stem, not read by the decoder.
"""

import argparse
import json
import warnings
from collections import defaultdict
from importlib.util import find_spec
from pathlib import Path

import numpy as np

from rehearsal.polytrack.instruments import estimate_tempo, transcribe_parts
from rehearsal.polytrack.player import _render

SR = 44100
START = 15.0
LENGTH = 20
TOLERANCE = 0.050


def score(reference, predicted):
    """Maximum cardinality one-to-one matching by pitch and onset within 50 ms."""

    def group(notes):
        by_pitch = defaultdict(list)
        for pitch, start, *_ in notes:
            by_pitch[pitch].append(start)
        return by_pitch

    ref = group(reference)
    found = group(predicted)
    matches = 0
    for pitch, starts in ref.items():
        candidates = sorted(found[pitch])
        i = 0
        for t in sorted(starts):
            while i < len(candidates) and candidates[i] < t - TOLERANCE:
                i += 1
            if i < len(candidates) and candidates[i] <= t + TOLERANCE:
                i += 1
                matches += 1
    total = len(reference) + len(predicted)
    return {
        "reference": len(reference),
        "predicted": len(predicted),
        "matches": matches,
        "f1": round(2 * matches / total, 4) if total else None,
    }


def drum_families(notes):
    """Relabel related GM sounds without dropping/deduplicating any hits."""
    mapping = {
        n: group[0]
        for group in ((35, 36), (38, 39, 40), (42, 44, 46), (49, 52, 55, 57))
        for n in group
    }
    return [(mapping.get(pitch, pitch), start) for pitch, start, *_ in notes]


def bass_check():
    """Use one repeatable sequence across all eight GM bass programs."""
    rng = np.random.default_rng(8821)
    bpm = 122
    period = 60 / bpm
    reference = []
    for i in range(64):
        start = 0.1 + i * period
        end = start + rng.uniform(0.5, 0.99) * period
        reference.append((int(rng.integers(28, 56)), start, end, int(rng.integers(75, 106))))
    rows = []
    for program in range(32, 40):
        track = {"program": program, "ch": 0, "notes": reference}
        x = _render(track, SR, round(SR * (len(reference) * period + 0.25)))
        events = transcribe_parts({"bass": x}, SR, bpm, 0.1)
        rows.append(dict(program=program, **score(reference, events.get("bass", []))))
    return rows


def evaluate(path):
    import pretty_midi

    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        song = pretty_midi.PrettyMIDI(str(path))
    _, bpms = song.get_tempo_changes()
    if np.ptp(bpms) > 0.001:
        return {"skipped": "tempo changes"}
    refs = {"bass": [], "drums": []}
    audio = {key: np.zeros(SR * LENGTH, dtype="float32") for key in refs}
    for inst in song.instruments:
        if not inst.is_drum and not 32 <= inst.program <= 39:
            continue
        key = "drums" if inst.is_drum else "bass"
        notes = [
            (
                int(n.pitch),
                float(n.start - START),
                min(float(n.end - START), LENGTH),
                int(n.velocity),
            )
            for n in inst.notes
            if START <= n.start < START + LENGTH
        ]
        if notes:
            refs[key].extend(notes)
            track = {"program": int(inst.program), "ch": 9 if inst.is_drum else 0, "notes": notes}
            audio[key] += _render(track, SR, SR * LENGTH)
    if not all(refs.values()):
        return {"skipped": "missing bass or drums in excerpt"}
    bpm, phase = estimate_tempo(audio["drums"], SR)
    result = transcribe_parts(audio, SR, bpm, phase)
    drums = [n for k in ("kick", "snare", "hats", "cymbals") for n in result.get(k, [])]
    target = float(bpms[0])
    return {
        "reference_bpm": round(target, 3),
        "estimated_bpm": bpm,
        "tempo_within_2_percent": abs(bpm / target - 1) <= 0.02,
        "tempo_with_octaves": min(abs(bpm / (m * target) - 1) for m in (0.5, 1, 2)) <= 0.02,
        "bass": score(refs["bass"], result.get("bass", [])),
        "drums": score(refs["drums"], drums),
        "drum_families": score(drum_families(refs["drums"]), drum_families(drums)),
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scores", nargs="*", type=Path)
    parser.add_argument(
        "--bass-check",
        action="store_true",
        help="Render a deterministic GM bass test without MIDI files",
    )
    args = parser.parse_args()
    if bool(args.scores) == args.bass_check:
        parser.error("Provide MIDI files or --bass-check")
    midi = find_spec("pretty_midi")
    if (
        not find_spec("tinysoundfont")
        or not midi
        or not midi.origin
        or not Path(midi.origin).with_name("TimGM6mb.sf2").is_file()
    ):
        parser.error("Install tinysoundfont and pretty_midi with TimGM6mb.sf2 before benchmarking.")
    import tinysoundfont  # noqa: F401  # Ensure the synthesizer loads without fallback.

    if args.bass_check:
        print(json.dumps(bass_check(), indent=2))
        raise SystemExit

    rows = []
    for i, path in enumerate(args.scores, 1):
        try:
            result = evaluate(path)
        except (OSError, EOFError, ValueError, IndexError) as exc:
            result = {"skipped": type(exc).__name__}
        rows.append(dict(case=i, **result))
    print(json.dumps(rows, indent=2))
