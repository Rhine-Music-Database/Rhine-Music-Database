"""Small NumPy signal kernels for Polytrack's fixed windows and peak criteria."""

import numpy as np


def fast_length(n):
    """Next smooth tempo FFT size. Keep the frequency grid used by previous analyses."""
    if n < 1:
        raise ValueError("FFT length must be positive")
    while True:
        remainder = n
        for factor in (2, 3, 5, 7, 11):
            while remainder % factor == 0:
                remainder //= factor
        if remainder == 1:
            return n
        n += 1


def _windows(x, width, axis=-1, mode="symmetric"):
    radius = width // 2
    pad = [(0, 0)] * x.ndim
    pad[axis] = (radius, radius)
    return np.lib.stride_tricks.sliding_window_view(np.pad(x, pad, mode=mode), width, axis=axis)


def gaussian(x, sigma, axis=-1, mode="symmetric"):
    radius = int(4 * sigma + .5)
    kernel = np.exp(-.5 * (np.arange(-radius, radius + 1) / sigma) ** 2)
    kernel /= kernel.sum()
    windows = _windows(x, len(kernel), axis, mode)
    return np.einsum("...k,k->...", windows, kernel).astype(x.dtype, copy=False)


def running_mean(x, width):
    """Centered odd-width mean on the final axis, reflecting about the sample edges."""
    radius = width // 2
    pad = [(0, 0)] * (x.ndim - 1) + [(radius + 1, radius)]
    total = np.cumsum(np.pad(x, pad, mode="symmetric"), axis=-1, dtype="d")
    return ((total[..., width:] - total[..., :-width]) / width).astype(x.dtype)


def maximum(x, width, axis=-1):
    return _windows(x, width, axis).max(axis=-1)


def median(x, width):
    return np.median(_windows(x, width), axis=-1)


def peaks(x, *, distance, prominence, height=-np.inf):
    """Plateau midpoints, then minimum height, distance and prominence in this order."""
    if len(x) < 3:
        return np.empty(0, dtype=int)
    x = np.asarray(x, dtype="d")
    changes = np.flatnonzero(x[1:] != x[:-1])
    left, right = changes[:-1] + 1, changes[1:]
    keep = (x[left] > x[left - 1]) & (x[right] > x[right + 1]) & (x[left] >= height)
    candidates = (left[keep] + right[keep]) // 2
    if not len(candidates):
        return candidates
    # Tall peaks suppress nearby lower ones before testing prominence. A peak
    # is prominent enough if each side falls by the threshold before rising
    # above its height; no need to walk to the bottom of long valleys.
    excluded = np.zeros(len(x), dtype=bool)
    result = []
    for p in candidates[np.argsort(x[candidates])[::-1]]:
        if excluded[p]:
            continue
        excluded[max(0, p - distance + 1) : p + distance] = True
        high = x[p]
        for step in (-1, 1):
            i = p + step
            while 0 <= i < len(x) and x[i] <= high and high - x[i] < prominence:
                i += step
            if not 0 <= i < len(x) or x[i] > high:
                break
        else:
            result.append(p)
    return np.array(sorted(result), dtype=int)


def stft(x, sr, width):
    """Centered stereo Hann STFT, one-sided spectrum with a 75% overlap."""
    hop = width // 4
    half = width // 2
    padded = np.pad(x, ((0, 0), (half, half + (-x.shape[1]) % hop)))
    windows = np.lib.stride_tricks.sliding_window_view(padded, width, axis=1)[:, ::hop]
    hann = np.hanning(width + 1)[:-1].astype("f")
    z = np.fft.rfft(windows * hann).astype("complex64", copy=False)
    z /= half
    return np.fft.rfftfreq(width, 1 / sr), np.arange(z.shape[1]) * hop / sr, z.swapaxes(1, 2)


def istft(z):
    width = 2 * (z.shape[1] - 1)
    hop = width // 4
    half = width // 2
    hann = np.hanning(width + 1)[:-1].astype("f")
    frames = np.fft.irfft(z.swapaxes(1, 2)).astype("f", copy=False)
    frames *= hann * half
    length = (z.shape[-1] - 1) * hop + width
    audio = np.zeros((len(z), length), "f")
    power = np.zeros(length, "f")
    # Every fourth frame is disjoint, so a whole phase can be accumulated at once.
    for phase in range(4):
        part = frames[:, phase::4]
        span = slice(phase * hop, phase * hop + part.shape[1] * width)
        audio[:, span] += part.reshape(len(z), -1)
        power[span].reshape(-1, width)[:] += hann**2
    return audio[:, half:-half] / power[half:-half]
