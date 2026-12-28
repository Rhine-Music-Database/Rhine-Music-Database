"""Offline control experiment for a sustained-tone mask on the six-stem residual.

Usage: python -m rehearsal.tools.probe_strings SAMPLES [SESSION ...]

SAMPLES should have violin/, cello/, piano/, guitar-acoustic/ and flute/ with
individual MP3 notes (e.g. A4.mp3). For the controls we used N. P. Brosowsky's
Tone.js Instruments samples (CC BY 3.0, https://github.com/nbrosowsky/tonejs-instruments).
Note files came from tonejs-instrument-{name}-mp3 packages, version 1.1.1 for
violin and cello, 1.1.2 for other instruments. Only the first two seconds of
each note are used. Each SESSION is a local RHINE analysis folder. No audio is written.

Retained energy describes how much audio passes through the mask. It cannot
establish the presence or amount of strings in an unlabeled session. Equal-RMS
mixtures of isolated notes are intentionally easier than real music.
"""
import argparse
import json
from pathlib import Path

import numpy as np
import soundfile as sf
import soxr

RATE = 16000
SIZE = 1024
HOP = SIZE // 4
WINDOW = np.hanning(SIZE + 1)[:-1]
NOTES = ("G3", "A3", "C4", "E4", "G4", "A4", "C5")
INSTRUMENTS = ("violin", "cello", "piano", "guitar-acoustic", "flute")


def read(path, start=0., duration=2.):
    with sf.SoundFile(path) as f:
        f.seek(round(start * f.samplerate))
        mono = f.read(round(duration * f.samplerate), always_2d=True, dtype="float32").mean(axis=1)
        if not len(mono) or not np.isfinite(mono).all():
            raise ValueError(f"invalid samples in {path}")
        return soxr.resample(mono, f.samplerate, RATE)


def masked_frames(frames):
    spec = np.fft.rfft(frames * WINDOW)
    # Slight pitch modulation should not reset the persistence test.
    power = np.abs(spec) ** 2
    padded = np.pad(power, ((0, 0), (2, 2)))
    local = sum(padded[:, k:k + power.shape[1]] for k in range(5))
    cumsum = np.vstack((np.zeros(local.shape[1]), local.cumsum(axis=0)))
    index = np.arange(len(frames))
    before = cumsum[index] - cumsum[np.maximum(0, index - 12)]
    after = cumsum[np.minimum(len(frames), index + 13)] - cumsum[index + 1]
    stable = np.minimum(before, after) / (np.maximum(before, after) + 1e-16)
    mask = np.clip((stable - .12) / .48, 0, 1)
    return np.fft.irfft(spec * mask) * WINDOW


def candidate(mono):
    """Keep partials persistent over ~0.4 s and suppress transients."""
    x = np.pad(mono, SIZE // 2)
    frames = np.lib.stride_tricks.sliding_window_view(x, SIZE)[::HOP]
    output = np.zeros_like(x, dtype=float)
    # Limit peak memory for full songs. Keep a 12-frame halo on both sides.
    for start in range(0, len(frames), 256):
        left = max(0, start - 12)
        stop = min(start + 256, len(frames))
        y = masked_frames(frames[left:stop + 12])[start - left:stop - left]
        for phase in range(SIZE // HOP):
            v = y[phase::SIZE // HOP].ravel()
            first = (start + phase) * HOP
            output[first:first + len(v)] += v
    # Four quarter-shifted periodic Hann windows have squared sum 1.5.
    return output[SIZE // 2:SIZE // 2 + len(mono)] / 1.5


def energy(x):
    return np.sum(x * x, dtype=float)


def retained(x):
    return energy(candidate(x)) / max(1e-18, energy(x))


def sisdr(x, reference):
    target = reference * (np.sum(x * reference) / max(1e-18, energy(reference)))
    return 10 * np.log10((energy(target) + 1e-18) / (energy(x - target) + 1e-18))


def controls(folder):
    pool = {}
    ratios = {}
    for name in INSTRUMENTS:
        group = {}
        for note in NOTES:
            path = folder / name / (note + ".mp3")
            if path.is_file():
                x = read(path)
                if len(x) < RATE or energy(x) < 1e-6:
                    continue
                group[note] = x
        if not group:
            raise ValueError(f"no usable {name} notes in {folder}")
        pool[name] = group
        values = [retained(x) for x in group.values()]
        ratios[name] = {"n": len(values), "median": round(float(np.median(values)), 4)}
    pairs = {}
    for first, second in (("violin", "piano"), ("cello", "guitar-acoustic"),
                          ("violin", "flute"), ("violin", "cello")):
        notes = sorted(pool[first].keys() & pool[second].keys())
        if len(notes) < 2:
            raise ValueError(f"{first} and {second} need at least two common pitches")
        for shift in (0, 1):
            deltas = []
            for i, note in enumerate(notes):
                x, y = pool[first][note], pool[second][notes[(i + shift) % len(notes)]]
                n = min(len(x), len(y))
                x, y = x[:n], y[:n]
                mix = x + y * np.sqrt(energy(x) / energy(y))
                deltas.append(sisdr(candidate(mix), x) - sisdr(mix, x))
            key = f"{first}+{second} " + ("different pitch" if shift else "unison")
            pairs[key] = {"n": len(deltas), "median_dSI_SDR_dB": round(float(np.median(deltas)), 2)}
    return {"retained_energy": ratios, "first_instrument_improvement": pairs}


def session(folder):
    data = json.loads((folder / "manifest.json").read_text(encoding="utf8"))
    start, duration = data["leadInMs"] / 1000, data["durationMs"] / 1000
    rows = {row["id"]: row for row in data["tracks"]}
    ratios = {}
    for stem in ("other", "guitar", "piano"):
        if not rows.get(stem, {}).get("audio"):
            continue
        path = (folder / rows[stem]["audio"]).resolve()
        if not path.is_relative_to(folder.resolve()):
            raise ValueError("stem outside session")
        x = read(path, start, duration)
        ratios[stem] = round(retained(x), 4)
    return {"model": data["model"], "duration_s": round(duration, 3), "retained_energy": ratios}


def model_controls(folder, device):
    """Evaluate the optional ONNX using the entire two-note mix as residual."""
    from rehearsal.polytrack.audio import decode
    from rehearsal.polytrack.demucs_onnx import _session
    from rehearsal.polytrack.strings_onnx import BLOCK, extract, model_path

    path = model_path()
    runtime = _session(path, device)

    def note(instrument, pitch):
        source = decode(folder / instrument / (pitch + ".mp3"))[:100000]
        audio = np.zeros((BLOCK, 2), "f")
        audio[14000:14000 + len(source)] = source
        return audio * (.04 / max(1.e-9, audio.std()))

    results = {}
    for a, b in (("violin", "piano"), ("cello", "guitar-acoustic"), ("violin", "flute")):
        notes = sorted(p for p in NOTES if all((folder / k / (p + ".mp3")).is_file() for k in (a, b)))
        if len(notes) < 2:
            raise ValueError(f"{a} and {b} need at least two common pitches")
        for shift in (0, 1):
            delta = []
            for i, pitch in enumerate(notes):
                target = note(a, pitch)
                mix = target + note(b, notes[(i + shift) % len(notes)])
                out = extract(mix, mix, device, path, session_factory=lambda *_: runtime)
                delta.append(sisdr(out, target) - sisdr(mix, target))
            key = f"{a}+{b} " + ("different pitch" if shift else "unison")
            results[key] = {"n": len(notes), "median_dSI_SDR_dB": round(float(np.median(delta)), 2)}
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("samples", type=Path)
    parser.add_argument("sessions", type=Path, nargs="*")
    parser.add_argument("--bowed", choices=("cpu", "dml"), help="Also evaluate the local bowed-strings ONNX")
    args = parser.parse_args()
    results = {"controls": controls(args.samples), "unlabeled": [session(p) for p in args.sessions]}
    if args.bowed:
        results["bowed"] = model_controls(args.samples, args.bowed)
    print(json.dumps(results, indent=2))
