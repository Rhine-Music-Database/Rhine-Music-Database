"""Decode sources locally; only model weights are fetched from the network."""

import subprocess
from pathlib import Path

import numpy as np
import soundfile as sf
import soxr

RATE = 44100
PARTS = ("vocals", "piano", "bass", "drums", "guitar", "other")
IMPORT_PARTS = (*PARTS, "violin", "cello")


def ffmpeg():
    try:
        from imageio_ffmpeg import get_ffmpeg_exe
        return get_ffmpeg_exe()
    except ImportError:
        return "ffmpeg"


def run_ffmpeg(arguments, *, data=None):
    """Keep terminal windows, native diagnostics and source paths out of the player."""
    try:
        return subprocess.run(
            [ffmpeg(), "-v", "error", "-nostdin", *arguments],
            input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True,
            timeout=300, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        ).stdout
    except subprocess.TimeoutExpired:
        raise RuntimeError("FFmpeg 音频处理超时") from None
    except (OSError, RuntimeError, subprocess.CalledProcessError):
        raise RuntimeError("FFmpeg 无法处理音频，请检查文件格式及分析组件") from None


def decode(path, start=0.0, duration=None):
    path = Path(path).resolve(strict=True)
    if start < 0 or (duration is not None and duration <= 0):
        raise ValueError("Invalid time range")
    try:
        with sf.SoundFile(path) as inp:
            if inp.channels > 2:
                raise RuntimeError("Use FFmpeg for multichannel downmix")
            inp.seek(min(len(inp), round(start * inp.samplerate)))
            n = -1 if duration is None else round(duration * inp.samplerate)
            x = inp.read(n, dtype="float32", always_2d=True)
            if inp.samplerate != RATE and len(x):
                x = soxr.resample(x, inp.samplerate, RATE)
    except (sf.LibsndfileError, RuntimeError):
        args = ["-ss", str(start), "-i", str(path)]
        if duration is not None:
            args += ["-t", str(duration)]
        args += ["-map", "0:a:0", "-ar", str(RATE), "-ac", "2", "-f", "f32le", "-"]
        x = np.frombuffer(run_ffmpeg(args), dtype="<f4").reshape(-1, 2).copy()
    if len(x) < RATE // 4 or not np.isfinite(x).all():
        raise ValueError(f"{path.name}: expected at least 0.25 s of finite audio")
    return np.repeat(x, 2, axis=1) if x.shape[1] == 1 else np.ascontiguousarray(x)


def load_stems(folder, start=0.0, duration=None):
    result = {}
    for name in IMPORT_PARTS:
        paths = [Path(folder) / (name + ext) for ext in (".wav", ".flac")]
        found = [p for p in paths if p.exists()]
        if found:
            result[name] = decode(found[0], start, duration)
    if not result:
        raise ValueError(f"No named stems found in {folder}")
    n = max(len(a) for a in result.values())
    for k, a in result.items():
        if len(a) != n:
            result[k] = np.pad(a, ((0, n - len(a)), (0, 0)))
    return result


def separate(x, device="auto", report=None, *, model="demucs", on_stems=None, on_download=None):
    """Run the selected six-source model in the runtime used by Basic Pitch."""
    callbacks = {"on_stems": on_stems} if on_stems is not None else {}
    if model == "roformer":
        from . import roformer_onnx

        path = roformer_onnx.model_path(on_download)
        return roformer_onnx.separate(x, device, path, report, **callbacks)
    if model != "demucs":
        raise ValueError("未知分轨模型")
    from .demucs_onnx import separate as infer
    from .pitch import demucs_graph

    return infer(x, device, demucs_graph(on_download), report, **callbacks)


def publish_prefix(on_stems, names, total, weights, start, end, scale=1.):
    """Normalize a finished range once and expose a read-only view of all finished samples."""
    total[:, start:end] *= (scale / weights[start:end])[None, :, None]
    prefix = total[:, :end]
    prefix.flags.writeable = False
    on_stems(dict(zip(names, prefix)))


def match_mix(mix, stems, sr=RATE):
    """Project model outputs onto the source mixture, in place, before rendering.

    Use a shared stereo gain per source. Interpolate 50 ms power ratios to
    avoid clicks, leaving silent stems silent. Unassigned sound during total
    model silence belongs to the residual instrument, never the singer.
    """
    hop = max(1, round(.05 * sr))
    starts = np.arange(0, len(mix), hop)
    centers = (starts + np.minimum(starts + hop, len(mix)) - 1) / 2
    powers = np.empty((len(stems), len(starts)), dtype="f")
    for i, audio in enumerate(stems.values()):
        powers[i] = np.add.reduceat(np.einsum("ij,ij->i", audio, audio), starts)
    total = powers.sum(axis=0)
    silent = total <= 1.e-20
    powers[:, silent] = 0
    powers[list(stems).index("other"), silent] = 1
    powers /= np.where(silent, 1, total)
    for start in range(0, len(mix), 10 * sr):
        stop = min(start + 10 * sr, len(mix))
        chunk = slice(start, stop)
        residual = mix[chunk].copy()
        for audio in stems.values():
            residual -= audio[chunk]
        t = np.arange(start, stop)
        for audio, weights in zip(stems.values(), powers):
            gain = np.interp(t, centers, weights).astype("f")
            audio[chunk] += residual * gain[:, None]
