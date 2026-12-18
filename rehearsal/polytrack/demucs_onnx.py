"""Six-source HTDemucs 5c90dfd2: ONNX branches with host-side STFT and overlap-add."""

import os
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, nullcontext
from contextvars import ContextVar

import numpy as np

from .audio import publish_prefix

SOURCES = ("drums", "bass", "other", "vocals", "guitar", "piano")
PROVIDERS = {"cpu": "CPUExecutionProvider", "cuda": "CUDAExecutionProvider",
             "mps": "CoreMLExecutionProvider", "dml": "DmlExecutionProvider"}
SEGMENT = 343980  # 39/5 s at 44.1 kHz
NFFT = 4096
HOP = NFFT // 4
FRAMES = (SEGMENT + HOP - 1) // HOP
PAD = 3 * HOP // 2
STRIDE = int(.65 * SEGMENT)
WINDOW = np.hanning(NFFT + 1)[:-1].astype("f")  # periodic Hann


def _spectrum(wave):
    """(2, segment) -> (1, 4, bins, frames), left real/imag then right real/imag."""
    # The original centered STFT discards its first and last two hop columns.
    # Omitting the outer 2*HOP of reflection directly gives the retained frames.
    padded = np.pad(wave, ((0, 0), (PAD, PAD + FRAMES * HOP - SEGMENT)), mode="reflect")
    frames = np.lib.stride_tricks.sliding_window_view(padded, NFFT, axis=-1)[:, ::HOP]
    z = np.fft.rfft(frames * WINDOW, norm="ortho").astype("complex64", copy=False)[..., :-1]
    packed = z.view("f").reshape(2, FRAMES, NFFT // 2, 2).transpose(0, 3, 2, 1)
    return np.ascontiguousarray(packed.reshape(1, 4, NFFT // 2, FRAMES))


def _inverse(spectrum):
    """Unpack a single stem, restoring the missing Nyquist bin with zeros."""
    z = np.empty((2, FRAMES, NFFT // 2 + 1), dtype="complex64")
    z.real[..., :-1] = spectrum[0::2].transpose(0, 2, 1)
    z.imag[..., :-1] = spectrum[1::2].transpose(0, 2, 1)
    z[..., -1] = 0
    frames = np.fft.irfft(z, norm="ortho").astype("f", copy=False)
    # With four overlapping periodic Hann windows the sum of squares is 3/2.
    # The zero-filled edge frames still count in the normalizer.
    frames *= WINDOW / np.float32(1.5)
    result = np.zeros((2, (FRAMES + 3) * HOP), "f")
    for phase in range(4):
        strip = frames[:, phase::4].reshape(2, -1)
        result[:, phase * HOP : phase * HOP + strip.shape[-1]] += strip
    return result[:, PAD : PAD + SEGMENT]


_selected_adapter = ContextVar("selected_dml_adapter", default=None)


@contextmanager
def use_dml_adapter(index):
    """Use the same DXGI device for all ONNX sessions in one analysis attempt."""
    token = _selected_adapter.set(str(index))
    try:
        yield
    finally:
        _selected_adapter.reset(token)


def dml_adapter():
    selected = _selected_adapter.get()
    if selected is not None:
        return selected
    name = "RHINE_DML_ADAPTER" if "RHINE_DML_ADAPTER" in os.environ else "DESKPET_DML_ADAPTER"
    adapter = os.environ.get(name, "0")
    if not adapter.isascii() or not adapter.isdigit() or len(adapter) > 10 or int(adapter) > 2**31 - 1:
        raise ValueError(f"{name} 需要非负整数")
    return adapter


class AcceleratorError(RuntimeError):
    """Only accelerator failures qualify for retry on another device."""


def automatic_device():
    import onnxruntime as ort

    available = ort.get_available_providers()
    if PROVIDERS["dml"] in available:
        try:
            dml_adapter()
        except ValueError:
            pass
        else:
            return "dml"
    return "cuda" if PROVIDERS["cuda"] in available else "cpu"


def _session(model_path, device):
    import onnxruntime as ort

    if device == "auto":
        # Standalone CLI. The worker retries the entire job instead, so the
        # cache, optional strings model and activity all use the same backend.
        try:
            return _session(model_path, automatic_device())
        except AcceleratorError:
            pass
        return _session(model_path, "cpu")
    if PROVIDERS.get(device) not in ort.get_available_providers():
        raise ValueError(f"当前 ONNX Runtime 不支持设备 {device}，请选择 CPU")
    options = ort.SessionOptions()
    options.intra_op_num_threads = min(6, os.cpu_count() or 1)
    options.inter_op_num_threads = 1
    selected = [PROVIDERS[device]]
    if device == "dml":
        adapter = dml_adapter()
        options.enable_mem_pattern = False
        options.execution_mode = ort.ExecutionMode.ORT_SEQUENTIAL
        # DirectML graph fusion changes the output masks for BS-RoFormer-SW
        # on the tested NVIDIA driver. Disabling ORT optimizations alone does not help.
        options.add_session_config_entry("ep.dml.disable_graph_fusion", "1")
        selected = [(PROVIDERS[device], {"device_id": str(int(adapter))}), PROVIDERS["cpu"]]
    model = model_path if isinstance(model_path, bytes) else str(model_path)
    if device == "cpu":
        return ort.InferenceSession(model, options, providers=selected)
    try:
        session = ort.InferenceSession(model, options, providers=selected)
        session.disable_fallback()
        if session.get_providers()[:1] != [PROVIDERS[device]]:
            raise RuntimeError("ONNX Runtime 未使用指定设备")
    except Exception as exc:
        name = "DirectML" if device == "dml" else device.upper()
        raise AcceleratorError(f"{name} 初始化失败，请检查显卡和驱动或选择 CPU") from exc
    return session


def run_model(session, outputs, inputs):
    try:
        return session.run(outputs, inputs)
    except Exception as exc:
        # Some drivers allocate GPU memory lazily on the first inference.
        if session.get_providers()[:1] == [PROVIDERS["cpu"]]:
            raise
        raise AcceleratorError("加速设备推理失败，请检查显存或选择 CPU") from exc


def _predict(session, wave, transform=map):
    time, spectra = run_model(
        session, ["waveforms", "spectra"], {"mix": wave[None], "spectrum": _spectrum(wave)}
    )
    for stem, signal in zip(time[0], transform(_inverse, spectra[0])):
        stem += signal
    if not np.isfinite(time).all():
        raise ValueError("分轨模型返回了无效的音频样本")
    return time[0]


def separate(x, device, model_path, report=None, *, on_stems=None):
    """Return 44.1 kHz stereo stems using 35% overlap and deterministic zero shift."""
    x = np.asarray(x, dtype="f")
    if x.ndim != 2 or x.shape[1] != 2 or len(x) < 2 or not np.isfinite(x).all():
        raise ValueError("分轨需要有效的双声道音频")
    ref = x.mean(axis=1)
    center, scale = ref.mean(), ref.std(ddof=1)
    if scale < 1e-7:
        scale = x.std(ddof=1)
    if scale < 1e-7:
        if report:
            report(1.)
        return {name: np.zeros_like(x) for name in SOURCES}
    session = _session(model_path, device)
    total = np.zeros((len(SOURCES), len(x), 2), "f")
    weights = np.zeros(len(x), "f")
    triangle = np.arange(1, SEGMENT + 1, dtype="f")
    np.minimum(triangle, triangle[::-1], out=triangle)
    triangle /= triangle.max()
    offsets = range(0, len(x), STRIDE)
    wave = np.empty((2, SEGMENT), "f")
    # The six inverse FFTs are independent. Limit concurrent scratch buffers
    # to two and keep ONNX runs and overlap-add strictly in their original order.
    pool = ThreadPoolExecutor(2) if (os.cpu_count() or 1) >= 4 else nullcontext()
    with pool as executor:
        transform = executor.map if executor else map
        for index, offset in enumerate(offsets, 1):
            count = min(SEGMENT, len(x) - offset)
            # Center a short final chunk, reusing real context on the left.
            trim = (SEGMENT - count) // 2
            start = offset - trim
            a, b = max(0, start), min(len(x), start + SEGMENT)
            wave.fill(0)
            wave[:, a - start : b - start] = (x[a:b].T - center) / scale
            stems = _predict(session, wave, transform)[:, :, trim : trim + count]
            stems *= triangle[:count]
            total[:, offset : offset + count] += stems.transpose(0, 2, 1)
            weights[offset : offset + count] += triangle[:count]
            if on_stems is not None:
                # Only the prefix before the next hop is final after overlap-add.
                end = min(len(x), offset + STRIDE)
                publish_prefix(on_stems, SOURCES, total, weights, offset, end, scale)
            if report:
                report(index / len(offsets))
    if on_stems is None:
        total *= (scale / weights)[None, :, None]
    return dict(zip(SOURCES, total))
