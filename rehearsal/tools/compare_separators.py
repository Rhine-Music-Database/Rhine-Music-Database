"""Local CPU comparison against the shipped separator. Outputs metrics only.

Run with python -m rehearsal.tools.compare_separators CASES.json --scnet PATH --large PATH --roformer PATH.
To use only cached weights for the baseline set POLYTRACK_OFFLINE=1.
CASES.json is a list of objects with name, mix, optional start/duration in seconds
and optional aligned vocals/drums/instrumental references. Paths are relative to
the working directory. shift is the reference offset in 44.1 kHz frames.
"""

import argparse
import hashlib
import json
import math
from pathlib import Path
from time import perf_counter

import numpy as np

from rehearsal.polytrack import roformer_onnx as roformer
from rehearsal.polytrack.audio import RATE, decode, match_mix, separate
from rehearsal.polytrack.demucs_onnx import _session
from rehearsal.worker import continuous_vocal_state


# These exports have different fixed spectrogram layouts. Reject other graphs,
# including graphs with similar names but a different order of output stems.
SHA = {
    "scnet": "26027c926d6f7043875dd0c0d41bf0220857121680a9b4c1c3a09fe7f6b17113",
    "large": "b2dc586a1e0e6c0afe4915e9057ea29111397b7bbf589edc3d85de91de79cd72",
    "roformer": roformer.ROFORMER_SHA,
}
STEMS = {
    "scnet": ("drums", "bass", "other", "vocals"),
    "large": ("drums", "bass", "other", "vocals"),
    "roformer": roformer.SOURCES,
}
CHUNK = {"scnet": 485100, "large": 485100, "roformer": roformer.SEGMENT}
SCNET_WINDOW = np.full(4096, 1 / 64, dtype="f")


def stft(wave, model):
    if model == "roformer":
        return roformer.stft(wave)
    win = SCNET_WINDOW
    n = len(win)
    # Pad up to an odd number of hops before centering the analysis.
    wave = np.pad(wave, ((0, 0), (0, 475 * 1024 - wave.shape[-1])))
    x = np.pad(wave, ((0, 0), (n // 2, n // 2)), mode="reflect")
    frames = np.lib.stride_tricks.sliding_window_view(x, n, axis=-1)[:, ::n // 4]
    return np.fft.rfft(frames * win).astype("complex64").transpose(0, 2, 1)


def istft(spec, model):
    if model == "roformer":
        return roformer.istft(spec)
    win = SCNET_WINDOW
    n = len(win)
    hop = n // 4
    frames = np.fft.irfft(spec.transpose(0, 2, 1)).astype("f") * win
    count = frames.shape[1]
    size = (count - 1) * hop + n
    wave = np.zeros((2, size), dtype="f")
    weight = np.zeros(size, dtype="f")
    for phase in range(4):
        block = frames[:, phase::4].reshape(2, -1)
        span = slice(phase * hop, phase * hop + block.shape[1])
        wave[:, span] += block
        weight[span].reshape(-1, n)[:] += win**2
    keep = slice(n // 2, n // 2 + CHUNK[model])
    return wave[:, keep] / weight[keep]


def predict(session, wave, model):
    if model == "roformer":
        return roformer.predict(session, wave)
    spectrum = stft(wave, model)
    x = np.stack((spectrum.real, spectrum.imag), axis=1).reshape(1, 4, 2049, 476)
    names = ("spec", "out") if model == "scnet" else ("mix_spec", "stems_spec")
    (values,) = session.run([names[1]], {names[0]: np.ascontiguousarray(x)})
    parts = values.reshape(4, 2, 2, 2049, 476)
    real, imag = parts[:, :, 0], parts[:, :, 1]
    output = np.stack([istft(re + 1j * im, model) for re, im in zip(real, imag)])
    if output.shape != (len(STEMS[model]), 2, CHUNK[model]) or not np.isfinite(output).all():
        raise ValueError("Invalid model output")
    return output


def candidate(mix, model, path, *, device="cpu", report=None):
    if model == "roformer":
        return roformer.separate(mix, device, path, report, session_factory=_session)
    if len(mix) < 2 or mix.ndim != 2 or mix.shape[1] != 2 or not np.isfinite(mix).all():
        raise ValueError("Expected finite stereo audio")
    if not np.any(mix):
        return {key: np.zeros_like(mix) for key in STEMS[model]}
    session = _session(path, device)
    chunk = CHUNK[model]
    stride = chunk * 3 // 4
    total = np.zeros((len(STEMS[model]), 2, len(mix)), dtype="f")
    weight = np.zeros(len(mix), dtype="f")
    fade = np.bartlett(chunk + 2)[1:-1].astype("f")
    mono = mix.mean(axis=1)
    mean, scale = mono.mean(), mono.std(ddof=1)
    if scale < 1.e-6:
        scale = max(mix.std(ddof=1), 1.e-6)
    for start in range(0, len(mix), stride):
        # Keep the last window full of real context, including when only a few
        # samples are left. A short recording is padded equally on both ends.
        offset = max(0, min(start, len(mix) - chunk))
        block = ((mix[offset:offset + chunk] - mean) / scale).T
        pad = chunk - block.shape[1]
        if pad:
            block = np.pad(block, ((0, 0), (pad // 2, pad - pad // 2)), mode="reflect")
        out = predict(session, block, model)
        left = pad // 2
        count = min(chunk, len(mix))
        span = slice(offset, offset + count)
        total[:, :, span] += out[:, :, left:left + count] * fade[left:left + count]
        weight[span] += fade[left:left + count]
        if report:
            report((offset + count) / len(mix))
        if offset + count == len(mix):
            break
    total *= scale / weight
    return {key: np.ascontiguousarray(wave.T) for key, wave in zip(STEMS[model], total)}


def power(a, b):
    return float(np.einsum("ij,ij->", a, b, dtype="float64"))


def db(ratio):
    return round(10 * math.log10(max(1.e-15, ratio)), 3)


def si_sdr(estimate, reference):
    if estimate.shape != reference.shape:
        raise ValueError("Reference must cover the complete comparison interval")
    x = estimate - estimate.mean(dtype="float64")
    y = reference - reference.mean(dtype="float64")
    denom = power(x, x) * power(y, y)
    if denom <= 1.e-15:
        return None
    r2 = power(x, y)**2 / denom
    return db(r2 / max(1.e-15, 1 - r2))


def aligned_reference(source, start, shift, duration):
    # The measured offset is in output frames. Seeking directly by shift / RATE
    # would round to a *source* sample before resampling a 48 kHz master.
    seconds, frames = divmod(shift, RATE)
    if start + seconds < 0:
        raise ValueError("Reference starts after the requested interval")
    length = None if duration is None else duration + int(frames > 0)
    ref = decode(source, start + seconds, length)
    return ref[frames:] if duration is None else ref[frames:frames + round(duration * RATE)]


def evaluate(case, model, path=None):
    start, duration = case.get("start", 0.), case.get("duration")
    mix = decode(case["mix"], start, duration)
    t0 = perf_counter()
    stems = separate(mix, "cpu") if model == "demucs" else candidate(mix, model, path)
    elapsed = perf_counter() - t0
    state = continuous_vocal_state(mix, stems["vocals"], RATE)
    match_mix(mix, stems)
    energy = max(1.e-15, power(mix, mix))
    levels = {k: db(power(x, x) / energy) for k, x in stems.items()}
    row = dict(case=case["name"], model=model, seconds=round(len(mix) / RATE, 3),
               inference=round(elapsed, 3), vocalState=state, levels=levels)
    for source in ("vocals", "drums", "instrumental"):
        if source not in case:
            continue
        ref = aligned_reference(case[source], start, case.get("shift", 0), duration)[:len(mix)]
        output = mix - stems["vocals"] if source == "instrumental" else stems[source]
        row[source] = si_sdr(output, ref)
        if source == "drums":
            row["noDrums"] = si_sdr(mix - output, mix - ref)
        if source == "instrumental":
            row["original"] = si_sdr(mix, ref)
    if case.get("piano") and "piano" in stems:
        row["piano"] = si_sdr(stems["piano"], mix)
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cases", type=Path)
    parser.add_argument("--skip-baseline", action="store_true")
    for name in SHA:
        parser.add_argument("--" + name, type=Path)
    args = parser.parse_args()
    models = {} if args.skip_baseline else {"demucs": None}
    for name, expected in SHA.items():
        path = getattr(args, name)
        if path:
            with path.open("rb") as f:
                digest = hashlib.sha256()
                for data in iter(lambda: f.read(1024 * 1024), b""):
                    digest.update(data)
            if digest.hexdigest() != expected:
                parser.error(f"Unexpected SHA-256 for {name}")
            models[name] = path
    if not models:
        parser.error("No models selected")
    for case in json.loads(args.cases.read_text(encoding="utf-8")):
        for name, path in models.items():
            print(json.dumps(evaluate(case, name, path), allow_nan=False), flush=True)


if __name__ == "__main__":
    main()
