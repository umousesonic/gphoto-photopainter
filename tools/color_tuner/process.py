"""Match firmware color adjustment, Bayer dither, and six-color mapping."""

from __future__ import annotations

import io
from dataclasses import dataclass
from typing import Iterable, Sequence

import numpy as np
from PIL import Image

from .constants import (
    ADJUSTMENT_MAXIMUM,
    ADJUSTMENT_NEUTRAL,
    BAYER4X4,
    DISPLAY_HEIGHT,
    DISPLAY_WIDTH,
    PALETTE,
    PALETTE_INDICES,
    PALETTE_NAMES,
)


def clamp_u8(value: int) -> int:
    if value < 0:
        return 0
    if value > 255:
        return 255
    return value


def clamp_adjustment(value: int) -> int:
    if value < 0 or value > ADJUSTMENT_MAXIMUM:
        return ADJUSTMENT_NEUTRAL
    return int(value)


def lut_from_points(points: Sequence[tuple[int, int]]) -> np.ndarray:
    """Piecewise-linear 256-entry LUT using truncating integer math."""
    pts = sorted((int(x), int(y)) for x, y in points)
    if not pts:
        pts = [(0, 0), (255, 255)]
    if pts[0][0] != 0:
        pts.insert(0, (0, pts[0][1]))
    if pts[-1][0] != 255:
        pts.append((255, pts[-1][1]))
    cleaned: list[tuple[int, int]] = []
    for x, y in pts:
        y = clamp_u8(y)
        x = clamp_u8(x)
        if cleaned and x == cleaned[-1][0]:
            cleaned[-1] = (x, y)
        else:
            cleaned.append((x, y))
    if len(cleaned) == 1:
        cleaned.append((255, cleaned[0][1]))
    lut = np.empty(256, dtype=np.uint8)
    for i in range(len(cleaned) - 1):
        x0, y0 = cleaned[i]
        x1, y1 = cleaned[i + 1]
        span = x1 - x0
        if span <= 0:
            lut[x0] = clamp_u8(y0)
            continue
        for x in range(x0, x1 + 1):
            y = y0 + ((y1 - y0) * (x - x0)) // span
            lut[x] = clamp_u8(y)
    return lut


def is_identity_lut(lut: np.ndarray) -> bool:
    return lut.shape == (256,) and np.array_equal(lut, np.arange(256, dtype=np.uint8))


def to_rgb565_firmware(rgb: np.ndarray) -> np.ndarray:
    """Replicate JPEGDEC RGB565 expansion used in ImageRenderer::drawCallback."""
    r = (rgb[:, :, 0].astype(np.uint16) >> 3) << 3
    g = (rgb[:, :, 1].astype(np.uint16) >> 2) << 2
    b = (rgb[:, :, 2].astype(np.uint16) >> 3) << 3
    return np.stack((r, g, b), axis=-1).astype(np.uint8)


def fit_panel(image: Image.Image) -> Image.Image:
    """Center-crop to 800x480, matching Google's =w800-h480-c cover crop."""
    image = image.convert("RGB")
    src_w, src_h = image.size
    if src_w == DISPLAY_WIDTH and src_h == DISPLAY_HEIGHT:
        return image
    scale = max(DISPLAY_WIDTH / src_w, DISPLAY_HEIGHT / src_h)
    resized = image.resize(
        (max(1, round(src_w * scale)), max(1, round(src_h * scale))),
        Image.Resampling.LANCZOS,
    )
    left = max(0, (resized.width - DISPLAY_WIDTH) // 2)
    top = max(0, (resized.height - DISPLAY_HEIGHT) // 2)
    return resized.crop((left, top, left + DISPLAY_WIDTH, top + DISPLAY_HEIGHT))


def apply_adjustments(
    rgb: np.ndarray, brightness: int, contrast: int, saturation: int
) -> np.ndarray:
    """Integer saturation/contrast/brightness matching ImageRenderer::adjustRgb."""
    brightness = clamp_adjustment(brightness)
    contrast = clamp_adjustment(contrast)
    saturation = clamp_adjustment(saturation)
    r = rgb[:, :, 0].astype(np.int32)
    g = rgb[:, :, 1].astype(np.int32)
    b = rgb[:, :, 2].astype(np.int32)
    if saturation != ADJUSTMENT_NEUTRAL:
        luma = (77 * r + 150 * g + 29 * b) >> 8
        r = luma + ((r - luma) * saturation) // 100
        g = luma + ((g - luma) * saturation) // 100
        b = luma + ((b - luma) * saturation) // 100
    if contrast != ADJUSTMENT_NEUTRAL:
        r = ((r - 128) * contrast) // 100 + 128
        g = ((g - 128) * contrast) // 100 + 128
        b = ((b - 128) * contrast) // 100 + 128
    if brightness != ADJUSTMENT_NEUTRAL:
        r = (r * brightness) // 100
        g = (g * brightness) // 100
        b = (b * brightness) // 100
    stacked = np.stack((r, g, b), axis=-1)
    return np.clip(stacked, 0, 255).astype(np.uint8)


def apply_luma_curve(rgb: np.ndarray, lut: np.ndarray) -> np.ndarray:
    if is_identity_lut(lut):
        return rgb
    r = rgb[:, :, 0].astype(np.int32)
    g = rgb[:, :, 1].astype(np.int32)
    b = rgb[:, :, 2].astype(np.int32)
    luma = np.clip((77 * r + 150 * g + 29 * b) >> 8, 0, 255)
    out = lut[luma].astype(np.int32)
    scale_den = np.maximum(luma, 1)
    r = np.where(luma == 0, out, (r * out) // scale_den)
    g = np.where(luma == 0, out, (g * out) // scale_den)
    b = np.where(luma == 0, out, (b * out) // scale_den)
    stacked = np.stack((r, g, b), axis=-1)
    return np.clip(stacked, 0, 255).astype(np.uint8)


def apply_channel_curves(
    rgb: np.ndarray, red: np.ndarray, green: np.ndarray, blue: np.ndarray
) -> np.ndarray:
    out = rgb.copy()
    if not is_identity_lut(red):
        out[:, :, 0] = red[out[:, :, 0]]
    if not is_identity_lut(green):
        out[:, :, 1] = green[out[:, :, 1]]
    if not is_identity_lut(blue):
        out[:, :, 2] = blue[out[:, :, 2]]
    return out


def dither_and_quantize(rgb: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    height, width = rgb.shape[:2]
    rows = np.arange(height, dtype=np.int16)[:, None] & 3
    cols = np.arange(width, dtype=np.int16)[None, :] & 3
    dither = (BAYER4X4[rows, cols].astype(np.int16) - 8) * 7
    dithered = np.clip(rgb.astype(np.int16) + dither[:, :, None], 0, 255)
    palette = PALETTE[PALETTE_INDICES]
    diff = dithered[:, :, None, :].astype(np.int32) - palette[None, None, :, :]
    dist = np.sum(diff * diff, axis=-1)
    best = np.argmin(dist, axis=-1)
    indices = PALETTE_INDICES[best]
    mapped = PALETTE[indices].astype(np.uint8)
    return mapped, indices


@dataclass(frozen=True)
class ProcessResult:
    rgb: np.ndarray
    indices: np.ndarray
    stats: dict[str, int]


def palette_stats(indices: np.ndarray) -> dict[str, int]:
    counts = {name: 0 for name in PALETTE_NAMES}
    mapping = {0: "black", 1: "white", 2: "yellow", 3: "red", 5: "blue", 6: "green"}
    unique, freqs = np.unique(indices, return_counts=True)
    for index, count in zip(unique.tolist(), freqs.tolist()):
        name = mapping.get(int(index))
        if name is not None:
            counts[name] = int(count)
    return counts


def process_image(
    rgb: np.ndarray,
    brightness: int,
    contrast: int,
    saturation: int,
    luma_lut: np.ndarray,
    red_lut: np.ndarray,
    green_lut: np.ndarray,
    blue_lut: np.ndarray,
) -> ProcessResult:
    quantized = to_rgb565_firmware(rgb)
    adjusted = apply_adjustments(quantized, brightness, contrast, saturation)
    adjusted = apply_luma_curve(adjusted, luma_lut)
    adjusted = apply_channel_curves(adjusted, red_lut, green_lut, blue_lut)
    mapped, indices = dither_and_quantize(adjusted)
    return ProcessResult(rgb=mapped, indices=indices, stats=palette_stats(indices))


def luma_histogram(rgb: np.ndarray) -> np.ndarray:
    r = rgb[:, :, 0].astype(np.int32)
    g = rgb[:, :, 1].astype(np.int32)
    b = rgb[:, :, 2].astype(np.int32)
    luma = np.clip((77 * r + 150 * g + 29 * b) >> 8, 0, 255)
    return np.bincount(luma.ravel(), minlength=256)


def channel_histogram(rgb: np.ndarray, channel: int) -> np.ndarray:
    return np.bincount(rgb[:, :, channel].ravel(), minlength=256)


def decode_jpeg_bytes(data: bytes) -> tuple[Image.Image, bool]:
    with Image.open(io.BytesIO(data)) as image:
        image.load()
        cropped = image.size != (DISPLAY_WIDTH, DISPLAY_HEIGHT)
        return fit_panel(image), cropped


def rgb_from_image(image: Image.Image) -> np.ndarray:
    fitted = fit_panel(image)
    return np.asarray(fitted, dtype=np.uint8)


def image_from_rgb(rgb: np.ndarray) -> Image.Image:
    return Image.fromarray(rgb, mode="RGB")


def normalize_points(points: Iterable[tuple[int, int]]) -> list[tuple[int, int]]:
    return sorted((clamp_u8(x), clamp_u8(y)) for x, y in points)
