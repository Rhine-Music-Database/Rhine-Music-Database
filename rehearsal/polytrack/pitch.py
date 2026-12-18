"""Basic Pitch ONNX frame estimator without TensorFlow or the full Python frontend."""

from __future__ import annotations

import hashlib
import io
import json
import os
import ssl
import tempfile
import time
import urllib.request
import zipfile
import zlib
from contextlib import contextmanager
from contextvars import ContextVar
from functools import lru_cache
from pathlib import Path

import certifi
import numpy as np
import soxr

MODEL_SHA = "2c3c1d144bfa61ad236e92e169c13535c880469a12a047d4e73451f2c059a0ec"
WHEEL_SHA = "738adb503aae7fdfc7d1e1511aa0ce35052315f260a19531ef4c356708425db0"
WHEEL_SIZE = 758_279
WHEEL = (
    "https://files.pythonhosted.org/packages/99/0e/3a36d22562daeb0ae3c78ac78da3f8dba96543c5576ed57d4acb8ddbab5b/"
    "basic_pitch-0.4.0-py2.py3-none-any.whl"
)
DEMUCS_SHA = "34c22ccb381c6f9fdbf324f04e1e2fe21aaaf293f5ded163a162697ff9a02ddd"
DEMUCS_SIZE = 54_996_327
DEMUCS_FILE = "5c90dfd2-34c22ccb.th"
DEMUCS_URL = "https://dl.fbaipublicfiles.com/demucs/hybrid_transformer/" + DEMUCS_FILE


def download_reporter(report, stage, fraction, label="下载分轨模型"):
    """Keep the analysis position independent of the active network transfer."""
    def update(download):
        if download.get("probing"):
            report("正在测速并选择下载源", fraction)
            return
        report(label, fraction, download=download)
        if download["received"] == download["total"]:
            report(stage, fraction)

    return update


_pitch_download = ContextVar("pitch_download", default=None)


@contextmanager
def pitch_stage(report, stage, fraction):
    # The pitch session is loaded lazily by either vocal or instrumental transcription.
    report(stage, fraction)
    token = _pitch_download.set(download_reporter(report, stage, fraction, "下载音高模型"))
    try:
        yield
    finally:
        _pitch_download.reset(token)


def _check(blob, sha):
    if hashlib.sha256(blob).hexdigest() != sha:
        raise ValueError("Model checksum mismatch. Check the file in POLYTRACK_MODELS.")
    return blob


def demucs_graph(on_download=None):
    """Fill a weight-free ONNX graph from verified FP16 tensor bytes in memory.

    The upstream archive is read as a ZIP. Never deserialize its Python metadata.
    There is no converter or second copy of the expanded weights on disk.
    """
    header, body = Path(__file__).with_name("demucs6.graph").read_bytes().split(b"\n", 1)
    meta = json.loads(header)
    graph = zlib.decompress(body)
    output = io.BytesIO()
    cursor = 0
    with zipfile.ZipFile(model_file(True, on_download=on_download)) as archive:
        for position, key in meta["ranges"]:
            output.write(graph[cursor:position])
            output.write(np.frombuffer(archive.read(key), dtype="<f2").astype("<f4"))
            cursor = position
    output.write(graph[cursor:])
    return _check(output.getvalue(), meta["sha256"])


def verify_stream(source, sha, output=None, *, max_bytes=80 << 20, progress=None):
    digest = hashlib.sha256()
    total = 0
    # HTTPResponse.read(n) can wait for an entire block on a slow connection.
    read = getattr(source, "read1", source.read) if progress else source.read
    next_update = 0
    for block in iter(lambda: read(1 << 20), b""):
        total += len(block)
        if total > max_bytes:
            raise ValueError("Model file exceeds the expected download size")
        digest.update(block)
        if output is not None:
            output.write(block)
        if progress and total < max_bytes and time.monotonic() >= next_update:
            progress(dict(received=total, total=max_bytes))
            next_update = time.monotonic() + .2
    if digest.hexdigest() != sha:
        raise ValueError("Model checksum mismatch. Check the file in POLYTRACK_MODELS.")
    if progress:
        progress(dict(received=total, total=max_bytes))


def model_file(demucs=False, *, on_download=None):
    folder = Path(os.environ.get("POLYTRACK_MODELS", "~/.cache/polytrack")).expanduser()
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / (DEMUCS_FILE if demucs else "nmp.onnx")
    sha = DEMUCS_SHA if demucs else MODEL_SHA
    offline = os.environ.get("POLYTRACK_OFFLINE") == "1"
    if target.is_file():
        try:
            with target.open("rb") as source:
                verify_stream(source, sha)
            return target
        except ValueError:
            if offline:
                raise
    if offline:
        raise FileNotFoundError(f"Offline mode. Missing {target.name}")
    context = ssl.create_default_context()
    context.load_verify_locations(cafile=certifi.where())
    # Replace only after all checks succeed. Concurrent workers always see
    # either the existing file or the entire verified replacement.
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        pending = Path(tmp) / target.name
        download = pending if demucs else Path(tmp) / "basic_pitch.whl"
        # Pinned byte counts cover the archive on the wire, including the full wheel.
        size = DEMUCS_SIZE if demucs else WHEEL_SIZE
        if on_download:
            on_download(dict(received=0, total=size))
        with urllib.request.urlopen(
            DEMUCS_URL if demucs else WHEEL, timeout=90, context=context
        ) as response, download.open("wb") as output:
            verify_stream(response, sha if demucs else WHEEL_SHA, output, max_bytes=size, progress=on_download)
        if not demucs:
            with zipfile.ZipFile(download) as archive:
                with archive.open("basic_pitch/saved_models/icassp_2022/nmp.onnx") as source, pending.open("wb") as output:
                    verify_stream(source, sha, output)
        pending.replace(target)
    return target


@lru_cache(maxsize=1)
def _net():
    import onnxruntime as ort

    options = ort.SessionOptions()
    options.intra_op_num_threads = 2
    options.inter_op_num_threads = 1
    path = model_file(on_download=_pitch_download.get())
    return ort.InferenceSession(str(path), options, providers=["CPUExecutionProvider"])


def basic(x, sr):
    """Return center times in seconds and frame/onset matrices with MIDI bins 21..108."""
    x = np.asarray(x, dtype=np.float32)
    if x.ndim == 2:
        x = x.mean(axis=1)
    if sr != 22050:
        x = soxr.resample(x, sr, 22050)
    hop, size, context = 256, 43844, 28
    stride = 172 - 2 * context
    t = np.arange(0, len(x), hop) / 22050
    frames = np.zeros((len(t), 88), dtype=np.float32)
    onsets = np.zeros_like(frames)
    x = np.pad(x, (context * hop, size))
    for start in range(0, len(t), stride):
        y = x[start * hop : start * hop + size]
        if np.max(np.abs(y)) < 1e-5:
            continue
        model = _net()
        pred = model.run(
            ["StatefulPartitionedCall:1", "StatefulPartitionedCall:2"],
            {model.get_inputs()[0].name: y[None, :, None]},
        )
        n = min(stride, len(t) - start)
        for dest, block in zip((frames, onsets), pred):
            dest[start : start + n] = block[0, context : context + n]
    return t, frames, onsets
