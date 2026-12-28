"""Estimate chord symbols on the rehearsal's fixed four-beat grid.

Times here are relative to the excerpt, before any MIDI lead-in. The bass is
separate evidence for the root. Singing and percussion never vote for notes.
"""

import math

import numpy as np
import soxr

from .instruments import _mono, _spectra

_NAMES = "C C# D Eb E F F# G Ab A Bb B".split()
_SHAPES = (
    ("", (0, 4, 7), 0.), ("m", (0, 3, 7), 0.),
    ("7", (0, 4, 7, 10), .022), ("maj7", (0, 4, 7, 11), .022),
    ("m7", (0, 3, 7, 10), .022), ("m7b5", (0, 3, 6, 10), .035),
    ("dim", (0, 3, 6), .026), ("aug", (0, 4, 8), .035),
    ("sus2", (0, 2, 7), .032), ("sus4", (0, 5, 7), .032),
)
_TONAL = {"piano", "piano_low", "piano_high", "guitar", "other", "violin", "cello", "strings"}
_LABELS = [name + suffix for suffix, _, _ in _SHAPES for name in _NAMES]
_MASK = np.array([[float((i - root) % 12 in intervals) for i in range(12)]
                  for _, intervals, _ in _SHAPES for root in range(12)])
_NORM = np.sqrt(_MASK.sum(axis=1))
_COST = np.repeat([penalty for _, _, penalty in _SHAPES], 12)


def _unit(x):
    return x / np.maximum(np.linalg.norm(x, axis=-1, keepdims=True), 1.e-9)


def _spectral_chroma(stems, sr, edges):
    """Complement sparse MIDI notes with prominent, in-tune accompaniment peaks."""
    out = np.zeros((len(edges) - 1, 12))
    rate, hop, size = 8192, 410, 4096
    backing = None
    for key, wave in stems.items():
        if key in _TONAL and len(wave):
            channel = soxr.resample(_mono(wave), sr, rate)
            if backing is None:
                backing = channel
            else:
                backing += channel
    if backing is None or not len(backing):
        return out
    offset = 0
    for spectrum in _spectra(backing, 2048, hop, size):
        # Zero padding and a parabolic peak locate low notes between FFT bins.
        left, center, right = spectrum[:, 34:659], spectrum[:, 35:660], spectrum[:, 36:661]
        frames, peaks = np.nonzero((center > left) & (center >= right) &
                                   (center > .085 * center.max(axis=1, keepdims=True)))
        bins = peaks + 35
        a, b, c = (spectrum[frames, bins + delta] for delta in (-1, 0, 1))
        frequency = (bins + .5 * (a - c) / (a - 2 * b + c)) * rate / size
        midi = 69 + 12 * np.log2(frequency / 440)
        notes = np.rint(midi)
        strength = b ** .72 * np.exp(-5 * (midi - notes) ** 2)
        # Suppress the strong third harmonic of lower strings and keys.
        sub = np.rint(frequency / 3 * size / rate).astype(int)
        strength[spectrum[frames, sub] > .8 * b] *= .18
        idx = np.searchsorted(edges, (frames + offset) * hop / rate, side="right") - 1
        valid = (idx >= 0) & (idx < len(out))
        np.add.at(out, (idx[valid], notes[valid].astype(int) % 12), strength[valid])
        offset += len(spectrum)
    return out


def _features(parts, edges, step):
    tones = np.zeros((len(edges) - 1, 12))
    bass = np.zeros_like(tones)
    accents = np.zeros(len(tones))
    for key, events in parts.items():
        if key not in _TONAL and key not in ("bass", "kick"):
            continue
        for pitch, start, stop, velocity in events:
            first = max(0, math.floor((start - edges[0]) / step))
            near = round((start - edges[0]) / step)
            weight = (velocity / 100) ** 1.3
            if 0 <= near < len(tones) and abs(edges[near] - start) < .18 * step:
                accents[near] += weight * {"kick": 1., "bass": .8}.get(key, .22)
            if key == "kick":
                continue
            target = bass if key == "bass" else tones
            for i in range(first, min(len(tones), math.ceil((stop - edges[0]) / step))):
                seconds = min(stop, edges[i + 1]) - max(start, edges[i])
                if seconds > 0:
                    target[i, pitch % 12] += weight * seconds / step
    return tones, bass, accents


def _downbeat(tones, bass, accents):
    """Fold changes across four possible phases. Beat zero is a partial pickup."""
    if len(tones) <= 5:
        return 1
    strength = .35 * np.minimum(accents, 2.)
    for frame, factor in ((tones, 1.), (bass, .65)):
        normalized = _unit(frame)
        strength[1:] += factor * np.linalg.norm(np.diff(normalized, axis=0), axis=1)
    strength[:2] = 0  # the left edge of a clip is not evidence of a downbeat
    scores = np.bincount((np.arange(len(tones)) - 1) % 4, weights=strength, minlength=4)
    # Prefer the first complete beat if the evidence is tied.
    return int(np.argmax(scores + np.array([.02 * scores.sum(), 0, 0, 0]))) + 1


def _classify(tones, bass):
    """Cosine fit, with a small prior for root position and simpler spellings."""
    # A monophonic scale can visit every pitch in a chord across four
    # successive beats. Require some simultaneous harmonic evidence.
    if not np.any(np.count_nonzero(_unit(tones) > .18, axis=1) >= 2):
        return "N.C.", 0.
    profile = _unit(tones.sum(axis=0))
    if np.count_nonzero(profile > .12) < 3:
        return "N.C.", 0.
    low = _unit(bass.sum(axis=0))
    cosine = (_MASK @ profile) / _NORM
    score = cosine - _COST + np.tile(.12 * low + .055 * profile, len(_SHAPES))
    # Require actual evidence for each defining note, especially sevenths.
    weakest = np.min(np.where(_MASK, profile, 1.), axis=1)
    score[weakest < .115] = -1
    best = int(score.argmax())
    if score[best] < .73 or cosine[best] < .69:
        return "N.C.", 0.
    margin = score[best] - np.partition(score, -2)[-2]
    # This is a relative support score, not a calibrated probability.
    confidence = np.clip(.68 * (cosine[best] - .62) / .38 + 2 * margin, 0, 1)
    if confidence < .22:
        return "N.C.", 0.
    return _LABELS[best], round(float(confidence), 3)


def estimate_chords(parts, bpm, beat0, duration, *, stems=None, sr=44100):
    """Return one estimate per bar, splitting clear mid-bar changes in two."""
    if not all(map(math.isfinite, (bpm, beat0, duration))) or not 10 <= bpm <= 400 or duration <= 0:
        raise ValueError("Invalid chord grid")
    if _TONAL.isdisjoint(parts) and _TONAL.isdisjoint(stems or {}):
        return []
    step = 60 / bpm
    first = beat0 % step - step
    edges = first + step * np.arange(math.ceil((duration - first) / step) + 1)
    notes, bass, accents = _features(parts, edges, step)
    tones = _unit(np.sqrt(notes))
    if stems:
        spectrum = _spectral_chroma(stems, sr, edges)
        spectrum[spectrum.max(axis=1) < max(.001, .025 * np.percentile(spectrum.max(axis=1), 95))] = 0.
        tones = .58 * tones + .42 * _unit(spectrum)
    bass = _unit(bass)
    phase = _downbeat(tones, bass, accents)
    tones += .48 * bass
    chords = []

    def append(start, end, bar, estimate):
        a, b = max(0., edges[start]), min(duration, edges[end])
        if b - a > .001:
            label, confidence = estimate
            chords.append(dict(startMs=round(a * 1000, 3), endMs=round(b * 1000, 3),
                               bar=bar, label=label, confidence=confidence))

    for bar, start in enumerate(range(phase - 4, len(tones), 4)):
        left, right = max(0, start), min(len(tones), start + 4)
        middle = start + 2
        whole = _classify(tones[left:right], bass[left:right])
        if left < middle < right and min(edges[middle] - max(0, edges[left]),
                                         min(duration, edges[right]) - edges[middle]) >= 1.25 * step:
            a = _classify(tones[left:middle], bass[left:middle])
            b = _classify(tones[middle:right], bass[middle:right])
            if (a[0] != b[0] and min(a[1], b[1]) >= .4 and
                    (a[1] + b[1]) / 2 >= whole[1] + .08):
                append(left, middle, bar, a)
                append(middle, right, bar, b)
                continue
        append(left, right, bar, whole)
    return chords if any(c["label"] != "N.C." for c in chords) else []
