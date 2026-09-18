"""Yliluoma 2 + Blue Noise matching firmware / OpenDithering."""

from __future__ import annotations

import numpy as np

# OpenDithering spectra6-goodisplay measured sRGB, same order as firmware:
# black, white, green, blue, red, yellow
MEASURED = np.array(
    [
        [33, 29, 47],
        [154, 164, 162],
        [52, 91, 58],
        [24, 82, 139],
        [123, 25, 19],
        [161, 153, 3],
    ],
    dtype=np.float64,
)
PANEL_FROM_INK = np.array([0, 1, 6, 5, 3, 2], dtype=np.uint8)


def _srgb_to_linear(c: np.ndarray) -> np.ndarray:
    v = np.asarray(c, dtype=np.float64) / 255.0
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def _rgb_to_oklab(rgb: np.ndarray) -> np.ndarray:
    lr = _srgb_to_linear(rgb[..., 0])
    lg = _srgb_to_linear(rgb[..., 1])
    lb = _srgb_to_linear(rgb[..., 2])
    l = 0.4122214708 * lr + 0.5363325363 * lg + 0.0514459929 * lb
    m = 0.2119034982 * lr + 0.6806995451 * lg + 0.1073969566 * lb
    s = 0.0883024619 * lr + 0.2817188376 * lg + 0.6299787005 * lb
    l = np.cbrt(l)
    m = np.cbrt(m)
    s = np.cbrt(s)
    return np.stack(
        (
            0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
            1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s,
        ),
        axis=-1,
    )


def _rec709_luminance(rgb: np.ndarray) -> np.ndarray:
    lin = _srgb_to_linear(rgb)
    return 0.2126729 * lin[..., 0] + 0.7151522 * lin[..., 1] + 0.0721750 * lin[..., 2]


def _ign(x: np.ndarray, y: np.ndarray) -> np.ndarray:
    n = np.mod(0.06711056 * x + 0.00583715 * y, 1.0)
    return np.mod(52.9829189 * n, 1.0)


_INK_LUMA = _rec709_luminance(MEASURED)


def _build_candidate_lists(rgb: np.ndarray) -> np.ndarray:
    """rgb is (N, 3) source colors; returns (N, 64) ink indices."""
    n = rgb.shape[0]
    target = _rgb_to_oklab(rgb)
    sum_rgb = np.zeros((n, 3), dtype=np.float64)
    picks = np.empty((n, 64), dtype=np.uint8)
    for i in range(64):
        denom = float(i + 1)
        avg = (sum_rgb[:, None, :] + MEASURED[None, :, :]) / denom
        lab = _rgb_to_oklab(avg.reshape(-1, 3)).reshape(n, 6, 3)
        dist = np.sum((lab - target[:, None, :]) ** 2, axis=-1)
        best = np.argmin(dist, axis=1)
        picks[:, i] = best
        sum_rgb += MEASURED[best]
    order = np.argsort(_INK_LUMA[picks], axis=1, kind="stable")
    return np.take_along_axis(picks, order, axis=1)


def dither_yliluoma2_blue_noise(rgb: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Return (measured RGB preview, panel nibble indices)."""
    height, width = rgb.shape[:2]
    r = rgb[:, :, 0]
    g = rgb[:, :, 1]
    b = rgb[:, :, 2]
    keys = ((r.astype(np.uint32) >> 2) << 12) | ((g.astype(np.uint32) >> 2) << 6) | (
        b.astype(np.uint32) >> 2
    )
    unique_keys, inverse = np.unique(keys, return_inverse=True)
    flat_idx = np.arange(inverse.size)
    first_index = np.empty(unique_keys.size, dtype=np.intp)
    first_index[inverse[::-1]] = flat_idx[::-1]
    unique_rgb = np.stack(
        (r.ravel()[first_index], g.ravel()[first_index], b.ravel()[first_index]),
        axis=1,
    )
    lists = _build_candidate_lists(unique_rgb.astype(np.float64))

    cols, rows = np.meshgrid(np.arange(width), np.arange(height))
    idx = np.floor(_ign(cols.astype(np.float64), rows.astype(np.float64)) * 64.0).astype(
        np.int32
    )
    np.clip(idx, 0, 63, out=idx)
    ink = lists[inverse.reshape(height, width), idx]
    panel = PANEL_FROM_INK[ink]
    measured = MEASURED[ink].astype(np.uint8)
    return measured, panel
