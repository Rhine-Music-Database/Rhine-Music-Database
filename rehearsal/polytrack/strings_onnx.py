"""Optional bowed-strings estimate, constrained to the existing 'other' stem."""

import hashlib
import os
from pathlib import Path

import numpy as np

from .demucs_onnx import _session, run_model
from .dsp import istft

STRINGS_FILE = "bowed_strings_v1.onnx"
STRINGS_SHA = "ca8de65c8e2ece7e1039e6b334697b5b5b4b28d9cf7aceb1c22424eef319fe48"
BLOCK = 131072
HOP = BLOCK * 3 // 4
WINDOW = np.hanning(2049)[:-1].astype("f")


def model_path():
    folder = Path(os.environ.get("POLYTRACK_MODELS", "~/.cache/polytrack")).expanduser()
    path = folder / STRINGS_FILE
    if not path.is_file():
        raise FileNotFoundError(f"缺少弓弦乐组模型，请将 {STRINGS_FILE} 放入 {folder}，或关闭弓弦乐组选项")
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    if digest.hexdigest() != STRINGS_SHA:
        raise ValueError(f"弓弦乐组模型校验失败，请检查 {path.name}")
    return path


def project(spec, other):
    """Shared L/R mask. Do not add a second, overlapping copy of the full mix."""
    if spec.shape != (2, 1025, 257, 2) or not np.isfinite(spec).all():
        raise ValueError("弓弦乐组模型返回了无效的频谱")
    x = np.pad(other, ((0, 0), (1024, 1024)), mode="reflect")
    frames = np.lib.stride_tricks.sliding_window_view(x, 2048, axis=1)[:, ::512]
    base = np.fft.rfft(frames * WINDOW).astype("complex64").swapaxes(1, 2)
    power = (base.real ** 2 + base.imag ** 2).sum(axis=0)
    aligned = (spec[..., 0] * base.real + spec[..., 1] * base.imag).sum(axis=0)
    mask = np.clip(aligned / np.maximum(power, 1.e-10), 0., 1.)
    # dsp.istft expects spectra normalized by the window sum.
    return istft(base * mask / 1024.)


def extract(mix, other, device, path, report=None, *, session_factory=None):
    """Provide full-mix context, but separate only sound present in other."""
    if mix.shape != other.shape or mix.ndim != 2 or mix.shape[1] != 2 or len(mix) < 2:
        raise ValueError("弓弦乐组分离需要对齐的双声道音频")
    output = np.zeros_like(other, dtype="f")
    if not np.any(other):
        return output
    session = (session_factory or _session)(path, device)
    fade = np.bartlett(BLOCK + 2)[1:-1].astype("f")
    weights = np.zeros(len(mix), dtype="f")
    length = min(BLOCK, len(mix))
    pad = BLOCK - length
    left = pad // 2
    keep = slice(left, left + length)
    for start in range(0, len(mix), HOP):
        offset = min(start, len(mix) - length)
        span = slice(offset, offset + length)
        audio, residual = mix[span].T, other[span].T
        if pad:
            padding = ((0, 0), (left, pad - left))
            audio = np.pad(audio, padding, mode="reflect")
            residual = np.pad(residual, padding, mode="reflect")
        spec, = run_model(session, None, {"audio": np.ascontiguousarray(audio[None], dtype="f")})
        block = project(spec, residual)
        output[span] += (block[:, keep] * fade[keep]).T
        weights[span] += fade[keep]
        if report:
            report((offset + length) / len(mix))
        if offset + length == len(mix):
            break
    output /= weights[:, None]
    if not np.isfinite(output).all():
        raise ValueError("弓弦乐组分离失败，请检查设备")
    return output
