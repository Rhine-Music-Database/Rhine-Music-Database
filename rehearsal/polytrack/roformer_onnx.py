"""Six-source BS-RoFormer-SW using the pinned FP16 ONNX export."""

import errno
import http.client
import os
from pathlib import Path
import shutil
import ssl
import tempfile
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor, wait

import certifi
import numpy as np

from .audio import publish_prefix
from .demucs_onnx import _session, run_model
from .pitch import verify_stream

ROFORMER_FILE = "bs_roformer_sw_6stem_fp16.onnx"
ROFORMER_SHA = "d3d2bac77a7023282cb5f35a5807179e34076b60589867b572275f1a8ec36444"
ROFORMER_SIZE = 352_778_874
MODEL_HOSTS = ("huggingface.co", "hf-mirror.com")
PROBE_BYTES = 512 * 1024
PROBE_TIMEOUT = 6.
SOURCES = ("bass", "drums", "other", "vocals", "guitar", "piano")
SEGMENT = 176400  # Fixed four-second graph at 44.1 kHz
STRIDE = SEGMENT * 3 // 4
NFFT = 2048
HOP = NFFT // 4
FRAMES = SEGMENT // HOP + 1
WINDOW = np.hanning(NFFT + 1)[:-1].astype("f")


def _probe_speed(url, context, deadline):
    """Sample the actual model payload, excluding connection and redirect latency."""
    request = urllib.request.Request(url, headers={"Range": f"bytes=0-{PROBE_BYTES - 1}"})
    try:
        with urllib.request.urlopen(request, timeout=4, context=context) as response:
            if response.status == 206:
                if response.headers.get("Content-Range") != f"bytes 0-{PROBE_BYTES - 1}/{ROFORMER_SIZE}":
                    return 0.
            elif response.status != 200 or response.headers.get("Content-Length") != str(ROFORMER_SIZE):
                return 0.
            # A server may ignore Range. Bound both the sample and the time spent on trickle feeds.
            start = time.monotonic()
            end = min(deadline, start + 2.)
            received = 0
            while received < PROBE_BYTES and time.monotonic() < end:
                block = response.read1(min(65536, PROBE_BYTES - received))
                if not block:
                    return 0.
                received += len(block)
            return received / max(time.monotonic() - start, .001)
    except (OSError, http.client.HTTPException, ValueError):
        return 0.


def _rank_sources(urls, context):
    deadline = time.monotonic() + PROBE_TIMEOUT
    pool = ThreadPoolExecutor(max_workers=len(urls))
    try:
        probes = {url: pool.submit(_probe_speed, url, context, deadline) for url in urls}
        done, _ = wait(probes.values(), timeout=max(0., deadline - time.monotonic()))
        speeds = {url: job.result() if job in done else 0. for url, job in probes.items()}
        # Retain both candidates, even when a proxy blocks range requests.
        return sorted(urls, key=speeds.get, reverse=True)
    finally:
        # A stalled DNS lookup or redirect must not hold up a healthy source.
        pool.shutdown(wait=False, cancel_futures=True)


def _download(path, report):
    path.parent.mkdir(parents=True, exist_ok=True)
    space_error = f"模型文件夹所在磁盘空间不足，请为 {ROFORMER_FILE} 留出约 353 MB。"
    if shutil.disk_usage(path.parent).free < ROFORMER_SIZE:
        raise OSError(errno.ENOSPC, space_error)
    context = ssl.create_default_context()
    context.load_verify_locations(cafile=certifi.where())
    # Prefer the player's cancellable job directory. Atomic publication requires
    # a temporary file on the same volume as the model cache.
    work = os.environ.get("RHINE_ANALYSIS_WORK")
    staging = work if work and os.stat(work).st_dev == path.parent.stat().st_dev else path.parent
    with tempfile.TemporaryDirectory(dir=staging) as tmp:
        pending = Path(tmp) / ROFORMER_FILE
        urls = [f"https://{host}/elicwhite/bs-roformer-sw-6stem-onnx/resolve/main/{ROFORMER_FILE}"
                for host in MODEL_HOSTS]
        if report:
            report(dict(probing=True, received=0, total=ROFORMER_SIZE))
        for url in _rank_sources(urls, context):
            if report:
                report(dict(received=0, total=ROFORMER_SIZE))
            with pending.open("wb") as output:
                try:
                    with urllib.request.urlopen(url, timeout=15, context=context) as response:
                        verify_stream(response, ROFORMER_SHA, output, max_bytes=ROFORMER_SIZE, progress=report)
                except OSError as exc:
                    if exc.errno == errno.ENOSPC:
                        raise OSError(errno.ENOSPC, space_error) from exc
                    continue
                except (http.client.HTTPException, ValueError):
                    continue
            pending.replace(path)
            return path
    raise RuntimeError("BS-RoFormer-SW 模型下载或校验失败，请检查网络后重试。")


def model_path(report=None):
    """Resolve explicit local weights first. Fetch only a missing default model."""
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
        if os.environ.get("POLYTRACK_OFFLINE") == "1":
            raise FileNotFoundError(f"离线模式下未找到 {ROFORMER_FILE}，请放入 {path.parent}")
        return _download(path, report)
    with path.open("rb") as source:
        try:
            verify_stream(source, ROFORMER_SHA, max_bytes=ROFORMER_SIZE)
        except ValueError as exc:
            raise ValueError(f"BS-RoFormer-SW 模型校验失败，请检查 {path.name}") from exc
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
