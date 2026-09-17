"""Compact color preset / LUT file used by the tuner and later by firmware."""

from __future__ import annotations

import json
from dataclasses import dataclass, field
from pathlib import Path

from .constants import (
    ADJUSTMENT_MAXIMUM,
    CURVE_POINT_LIMIT,
    IDENTITY_CURVE,
    PRESET_FORMAT,
    PRESET_MAGIC,
    PRESET_VERSION,
)
from .process import clamp_adjustment, lut_from_points, normalize_points


def _default_curves() -> dict[str, list[tuple[int, int]]]:
    identity = [tuple(IDENTITY_CURVE[0]), tuple(IDENTITY_CURVE[1])]
    return {
        "luma": list(identity),
        "red": list(identity),
        "green": list(identity),
        "blue": list(identity),
    }


@dataclass
class ColorPreset:
    brightness: int = 100
    contrast: int = 100
    saturation: int = 100
    curves: dict[str, list[tuple[int, int]]] = field(default_factory=_default_curves)

    def normalized(self) -> "ColorPreset":
        curves = {}
        for name in ("luma", "red", "green", "blue"):
            points = normalize_points(self.curves.get(name, IDENTITY_CURVE))
            if not points or points[0][0] != 0:
                y0 = points[0][1] if points else 0
                points.insert(0, (0, y0))
            if points[-1][0] != 255:
                points.append((255, points[-1][1]))
            if len(points) > CURVE_POINT_LIMIT:
                keep = [points[0]] + points[1:-1][: CURVE_POINT_LIMIT - 2] + [points[-1]]
                points = keep
            curves[name] = points
        return ColorPreset(
            brightness=clamp_adjustment(self.brightness),
            contrast=clamp_adjustment(self.contrast),
            saturation=clamp_adjustment(self.saturation),
            curves=curves,
        )

    def luts(self) -> dict[str, object]:
        preset = self.normalized()
        return {
            name: lut_from_points(preset.curves[name])
            for name in ("luma", "red", "green", "blue")
        }

    def to_json_dict(self) -> dict:
        preset = self.normalized()
        return {
            "format": PRESET_FORMAT,
            "version": PRESET_VERSION,
            "brightness": preset.brightness,
            "contrast": preset.contrast,
            "saturation": preset.saturation,
            "curves": {
                name: [list(point) for point in preset.curves[name]]
                for name in ("luma", "red", "green", "blue")
            },
        }

    def to_binary(self) -> bytes:
        """Control-point binary: typically ~29 bytes for identity curves."""
        preset = self.normalized()
        payload = bytearray()
        payload.extend(PRESET_MAGIC)
        payload.append(PRESET_VERSION)
        payload.append(preset.brightness)
        payload.append(preset.contrast)
        payload.append(preset.saturation)
        names = ("luma", "red", "green", "blue")
        for name in names:
            payload.append(len(preset.curves[name]))
        for name in names:
            for x, y in preset.curves[name]:
                payload.append(x)
                payload.append(y)
        return bytes(payload)


def preset_from_json_dict(data: dict) -> ColorPreset:
    if data.get("format") not in (PRESET_FORMAT, None) and "curves" not in data:
        raise ValueError("not a PhotoPainter color preset")
    curves = _default_curves()
    raw_curves = data.get("curves", {})
    for name in curves:
        points = raw_curves.get(name, IDENTITY_CURVE)
        curves[name] = [(int(x), int(y)) for x, y in points]
    brightness = int(data.get("brightness", 100))
    contrast = int(data.get("contrast", 100))
    saturation = int(data.get("saturation", 100))
    if max(brightness, contrast, saturation) > ADJUSTMENT_MAXIMUM:
        raise ValueError("adjustment out of range")
    return ColorPreset(
        brightness=brightness,
        contrast=contrast,
        saturation=saturation,
        curves=curves,
    ).normalized()


def load_preset(path: str | Path) -> ColorPreset:
    path = Path(path)
    data = path.read_bytes()
    if data.startswith(PRESET_MAGIC):
        return _from_binary(data)
    return preset_from_json_dict(json.loads(data.decode("utf-8")))


def save_preset(path: str | Path, preset: ColorPreset) -> Path:
    path = Path(path)
    preset = preset.normalized()
    suffix = path.suffix.lower()
    if suffix in {".pplut", ".bin"}:
        path.write_bytes(preset.to_binary())
        return path
    if suffix != ".json":
        path = path.with_suffix(".json")
    path.write_text(json.dumps(preset.to_json_dict(), separators=(",", ":")), encoding="utf-8")
    return path


def _from_binary(data: bytes) -> ColorPreset:
    if len(data) < 13 or data[:4] != PRESET_MAGIC:
        raise ValueError("invalid PPLT header")
    version = data[4]
    if version != PRESET_VERSION:
        raise ValueError(f"unsupported PPLT version {version}")
    brightness, contrast, saturation = data[5], data[6], data[7]
    counts = list(data[8:12])
    expected = 12 + 2 * sum(counts)
    if len(data) < expected:
        raise ValueError("truncated PPLT curve data")
    offset = 12
    curves = _default_curves()
    for name, count in zip(("luma", "red", "green", "blue"), counts):
        if count < 2 or count > CURVE_POINT_LIMIT:
            raise ValueError("invalid curve point count")
        points = []
        for _ in range(count):
            points.append((data[offset], data[offset + 1]))
            offset += 2
        curves[name] = points
    return ColorPreset(
        brightness=brightness,
        contrast=contrast,
        saturation=saturation,
        curves=curves,
    ).normalized()
