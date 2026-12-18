"""Basic Pitch ONNX frame estimator without TensorFlow or the full Python frontend."""

from __future__ import annotations

import hashlib
import io
import json
import os
import ssl
import tempfile
import urllib.request
import zipfile
import zlib
from functools import lru_cache
from pathlib import Path

import certifi
import numpy as np
import soxr

MODEL_SHA = "2c3c1d144bfa61ad236e92e169c13535c880469a12a047d4e73451f2c059a0ec"
WHEEL_SHA = "738adb503aae7fdfc7d1e1511aa0ce35052315f260a19531ef4c356708425db0"
WHEEL = (
    "https://files.pythonhosted.org/packages/99/0e/3a36d22562daeb0ae3c78ac78da3f8dba96543c5576ed57d4acb8ddbab5b/"
    "basic_pitch-0.4.0-py2.py3-none-any.whl"
)
DEMUCS_SHA = "34c22ccb381c6f9fdbf324f04e1e2fe21aaaf293f5ded163a162697ff9a02ddd"
DEMUCS_FILE = "5c90dfd2-34c22ccb.th"
DEMUCS_URL = "https://dl.fbaipublicfiles.com/demucs/hybrid_transformer/" + DEMUCS_FILE


def _check(blob, sha):
    if hashlib.sha256(blob).hexdigest() != sha:
        raise ValueError("Model checksum mismatch. Check the file in POLYTRACK_MODELS.")
    return blob


def demucs_graph():
    """Fill a weight-free ONNX graph from verified FP16 tensor bytes in memory.

    The upstream archive is read as a ZIP. Never deserialize its Python metadata.
    There is no converter or second copy of the expanded weights on disk.
    """
    header, body = Path(__file__).with_name("demucs6.graph").read_bytes().split(b"\n", 1)
    meta = json.loads(header)
    graph = zlib.decompress(body)
    output = io.BytesIO()
    cursor = 0
    with zipfile.ZipFile(model_file(True)) as archive:
        for position, key in meta["ranges"]:
            output.write(graph[cursor:position])
            output.write(np.frombuffer(archive.read(key), dtype="<f2").astype("<f4"))
            cursor = position
    output.write(graph[cursor:])
    return _check(output.getvalue(), meta["sha256"])


def verify_stream(source, sha, output=None, *, max_bytes=80 << 20, progress=None):
    digest = hashlib.sha256()
    total = 0
    percent = 0
    for block in iter(lambda: source.read(1 << 20), b""):
        total += len(block)
        if total > max_bytes:
            raise ValueError("Model file exceeds the expected download size")
        digest.update(block)
        if output is not None:
            output.write(block)
        if progress and total * 100 // max_bytes > percent:
            percent = total * 100 // max_bytes
            progress(percent)
    if digest.hexdigest() != sha:
        raise ValueError("Model checksum mismatch. Check the file in POLYTRACK_MODELS.")


def model_file(demucs=False):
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
        with urllib.request.urlopen(
            DEMUCS_URL if demucs else WHEEL, timeout=90, context=context
        ) as response, download.open("wb") as output:
            verify_stream(response, sha if demucs else WHEEL_SHA, output)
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
    return ort.InferenceSession(str(model_file()), options, providers=["CPUExecutionProvider"])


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
