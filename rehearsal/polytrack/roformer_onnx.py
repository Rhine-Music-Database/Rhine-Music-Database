"""Six-source BS-RoFormer-SW. Only the pinned local ONNX export is supported."""

import hashlib
import os
from pathlib import Path

import numpy as np

from .audio import publish_prefix
from .demucs_onnx import _session, run_model

ROFORMER_FILE = "bs_roformer_sw_6stem_fp16.onnx"
ROFORMER_SHA = "d3d2bac77a7023282cb5f35a5807179e34076b60589867b572275f1a8ec36444"
SOURCES = ("bass", "drums", "other", "vocals", "guitar", "piano")
SEGMENT = 176400  # Fixed four-second graph at 44.1 kHz
STRIDE = SEGMENT * 3 // 4
NFFT = 2048
HOP = NFFT // 4
FRAMES = SEGMENT // HOP + 1
WINDOW = np.hanning(NFFT + 1)[:-1].astype("f")


def model_path():
    """Check the local file before passing it to ORT. Never download weights."""
    name = "RHINE_ROFORMER_MODEL" if "RHINE_ROFORMER_MODEL" in os.environ else "DESKPET_ROFORMER_MODEL"
    override = os.environ.get(name)
    if override:
        path = Path(override)
        if not path.is_absolute():
            raise ValueError(f"{name} 需要绝对路径")
    else:
        path = Path(os.environ.get("POLYTRACK_MODELS", "~/.cache/polytrack")).expanduser() / ROFORMER_FILE
    if not path.is_file():
        if override:
            raise FileNotFoundError(f"未找到 {name} 指定的 BS-RoFormer-SW 模型文件，请检查 {path}")
        raise FileNotFoundError(
            f"请从 Hugging Face 或 hf-mirror 下载 {ROFORMER_FILE}，放入 {path.parent}"
        )
    sha = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1 << 20), b""):
            sha.update(block)
    if sha.hexdigest() != ROFORMER_SHA:
        raise ValueError(f"BS-RoFormer-SW 模型校验失败，请检查 {path.name}")
    return path


def stft(wave):
    """Centered, periodic Hann STFT. Channels precede frequency bins and time."""
    x = np.pad(wave, ((0, 0), (NFFT // 2, NFFT // 2)), mode="reflect")
    frames = np.lib.stride_tricks.sliding_window_view(x, NFFT, axis=-1)[:, ::HOP]
    return np.fft.rfft(frames * WINDOW).astype("complex64").transpose(0, 2, 1)


def istft(spec):
    frames = np.fft.irfft(spec.transpose(0, 2, 1)).astype("f") * WINDOW
    size = (FRAMES - 1) * HOP + NFFT
    wave = np.zeros((2, size), dtype="f")
    weight = np.zeros(size, dtype="f")
    for phase in range(4):
        block = frames[:, phase::4].reshape(2, -1)
        span = slice(phase * HOP, phase * HOP + block.shape[1])
        wave[:, span] += block
        weight[span].reshape(-1, NFFT)[:] += WINDOW**2
    keep = slice(NFFT // 2, NFFT // 2 + SEGMENT)
    return wave[:, keep] / weight[keep]


def predict(session, wave):
    spec = stft(wave)
    real, imag = run_model(session, ["out_spec_real", "out_spec_imag"], {
        "spec_real": np.ascontiguousarray(spec.real[None]),
        "spec_imag": np.ascontiguousarray(spec.imag[None]),
    })
    if real.shape != (1, len(SOURCES), 2, NFFT // 2 + 1, FRAMES) or imag.shape != real.shape:
        raise ValueError("BS-RoFormer-SW 分轨模型输出形状异常")
    out = np.stack([istft(re + 1j * im) for re, im in zip(real[0], imag[0])])
    if not np.isfinite(out).all():
        raise ValueError("BS-RoFormer-SW 分轨模型输出无效")
    return out


def separate(x, device, model_path, report=None, *, session_factory=None, on_stems=None):
    """Reconstruct stereo stems with 25% overlap and sample-exact alignment."""
    x = np.asarray(x, dtype="f")
    if x.ndim != 2 or x.shape[1] != 2 or len(x) < 2 or not np.isfinite(x).all():
        raise ValueError("分轨需要有效的双声道音频")
    if not np.any(x):
        if report:
            report(1.)
        return {name: np.zeros_like(x) for name in SOURCES}
    session = (session_factory or _session)(model_path, device)
    # Store time-major stereo buffers so returning six tracks needs no full-song copy.
    total = np.zeros((len(SOURCES), len(x), 2), dtype="f")
    weights = np.zeros(len(x), dtype="f")
    fade = np.bartlett(SEGMENT + 2)[1:-1].astype("f")
    for start in range(0, len(x), STRIDE):
        # Shift the final window left for real context. Only clips shorter
        # than the entire model window need reflection on the two ends.
        offset = max(0, min(start, len(x) - SEGMENT))
        block = x[offset:offset + SEGMENT].T
        count = block.shape[1]
        pad = SEGMENT - count
        left = pad // 2
        if pad:
            block = np.pad(block, ((0, 0), (left, pad - left)), mode="reflect")
        out = predict(session, block)
        span = slice(offset, offset + count)
        keep = slice(left, left + count)
        out[:, :, keep] *= fade[keep]
        total[:, span] += out[:, :, keep].transpose(0, 2, 1)
        weights[span] += fade[keep]
        if on_stems is not None:
            # The last window can move left by nearly a full stride. Its
            # actual start bounds the samples that no future chunk can change.
            end = len(x) if offset + count == len(x) else min(start + STRIDE, len(x) - SEGMENT)
            publish_prefix(on_stems, SOURCES, total, weights, offset, end)
        if report:
            report((offset + count) / len(x))
        if offset + count == len(x):
            break
    if on_stems is None:
        total *= (1. / weights)[None, :, None]
    return dict(zip(SOURCES, total))
