"""Compact, recording-based playing intervals for the desktop ensemble."""

import numpy as np
import soundfile as sf

from .audio import PARTS, RATE


def _power(x, hop):
    """Mean stereo energy per window. Opposite channel phases must not cancel."""
    n, tail = divmod(len(x), hop)
    full = x[:n * hop].reshape(n, hop, x.shape[1])
    power = np.einsum("ijk,ijk->i", full, full, dtype="d") / (hop * x.shape[1])
    if tail:
        block = x[-tail:]
        power = np.append(power, np.einsum("ij,ij->", block, block, dtype="d") / block.size)
    return power


def _reference(mix):
    # Guard the quiet ends of the song against tiny residuals from the separator.
    reference = np.maximum(mix, np.percentile(mix, 90) * .15**2)
    reference[mix <= 1.e-10] = np.inf
    return reference


def _intervals(reference, stem, rate, frames, *, drums=False):
    """Trigger near -20 dB relative to the mix, then sustain down to -25 dB."""
    audible = stem >= .002**2
    strong = audible & (stem >= reference * .10**2)
    weak = audible & (stem >= reference * .056**2)
    # One isolated 50 ms tick can be a valid drum hit. Other instruments
    # need at least two neighboring audible frames to start an animation.
    if not drums:
        strong &= np.r_[False, weak[:-1]] | np.r_[weak[1:], False]
    if not strong.any():
        return []
    # A quiet leak that never clears the release threshold must not keep a
    # member playing indefinitely. Hold at most 250 ms after a clear frame.
    positions = np.arange(len(stem))
    last = np.maximum.accumulate(np.where(strong, positions, -6))
    silence = np.maximum.accumulate(np.where(weak, -1, positions))
    playing = (last > silence) & (positions - last <= 5)
    edges = np.flatnonzero(np.diff(playing, prepend=False, append=False))
    ms = (edges * max(1, rate // 20) * 1000 // rate).tolist()
    limit = frames * 1000 // rate
    intervals = []
    for start, end in zip(ms[::2], ms[1::2]):
        start, end = max(0, start - 40), min(limit, end + 170)
        if intervals and intervals[-1][1] >= start:
            intervals[-1][1] = end
        elif start < end:
            intervals.append([start, end])
    return intervals


def stem_activity(mix, stems, rate=RATE):
    """Inspect unmodified separator output, including empty parts, in song time."""
    hop = max(1, rate // 20)
    source = _reference(_power(mix, hop))
    return {key: _intervals(source, _power(stems[key], hop), rate, len(mix), drums=key == "drums")
            if key in stems else [] for key in PARTS}


class ActivityProgress:
    """Accumulate 50 ms power levels only for newly finalized separator samples."""

    def __init__(self, mix, rate=RATE):
        self.rate = rate
        self.frames = len(mix)
        self.hop = max(1, rate // 20)
        # Use the whole mix from the outset so a quiet intro gets the same
        # thresholds during playback as in the finished manifest.
        self.source = _reference(_power(mix, self.hop))
        self.levels = {key: np.zeros_like(self.source) for key in PARTS}
        self.processed = 0
        self.activity = None

    def update(self, stems):
        end = len(next(iter(stems.values())))
        # Keep a partial frame for the next chunk, except at end of song.
        if end < self.frames:
            end -= end % self.hop
        if end <= self.processed:
            return
        left = self.processed // self.hop
        right = (end + self.hop - 1) // self.hop
        for key, levels in self.levels.items():
            if key in stems:
                levels[left:right] = _power(stems[key][self.processed:end], self.hop)
        self.processed = end
        # Recompute only the compact envelope, including joins across hops.
        self.activity = {
            key: _intervals(self.source[:right], levels[:right], self.rate, end, drums=key == "drums")
            for key, levels in self.levels.items()
        }


def recording_activity(folder, tracks, lead_in_ms):
    """Use actual recordings, skipping MIDI-only children and beat-alignment padding."""
    hop = RATE // 20

    def levels(path, skip=0):
        with sf.SoundFile(path) as recording:
            if recording.samplerate != RATE or recording.frames <= skip:
                raise ValueError("无效的音乐工作室音频")
            recording.seek(skip)
            blocks = recording.blocks(blocksize=hop * 80, always_2d=True, dtype="float32")
            return np.concatenate([_power(block, hop) for block in blocks]), recording.frames - skip

    mix, frames = levels(folder / "original.wav")
    source = _reference(mix)
    skip = round(lead_in_ms * RATE / 1000)
    result = {}
    for row in tracks:
        if not row.get("audio"):
            continue
        name = row["id"]
        if not name.isidentifier() or row["audio"] != f"audio/{name}.wav":
            raise ValueError("无效的音乐工作室分轨路径")
        power, length = levels(folder / row["audio"], skip)
        if length != frames:
            raise ValueError("音乐工作室分轨与原曲未对齐")
        result[name] = _intervals(source, power, RATE, frames, drums=name == "drums")
    return result
