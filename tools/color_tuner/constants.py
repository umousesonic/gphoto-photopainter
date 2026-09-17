"""Shared constants matching the ESP32 firmware image path."""

from __future__ import annotations

import numpy as np

DISPLAY_WIDTH = 800
DISPLAY_HEIGHT = 480

ADJUSTMENT_NEUTRAL = 100
ADJUSTMENT_MAXIMUM = 200
CURVE_POINT_LIMIT = 16

PHOTO_URL_PREFIX = "https://lh3.googleusercontent.com/"
LH3_HOST = "lh3.googleusercontent.com"
SEEK_PATTERN = 'id="_ij"'
SEEK_PATTERN_SINGLE = "id='_ij'"
BROWSER_USER_AGENT = (
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like "
    "Gecko) Chrome/120.0.0.0 Safari/537.36"
)
PHOTO_LIMIT = 100
PHOTO_ID_MAX = 512
PHOTO_ID_MIN = 20
HTTP_TIMEOUT_SEC = 60
CONNECT_TIMEOUT_SEC = 20
MAXIMUM_HTML_BYTES = 2 * 1024 * 1024
MAXIMUM_JPEG_BYTES = 2 * 1024 * 1024
REDIRECT_LIMIT = 8

PRESET_MAGIC = b"PPLT"
PRESET_VERSION = 1
PRESET_FORMAT = "photopainter-color-preset"

# Firmware kPalette, including unused panel index 4.
PALETTE = np.array(
    [
        [0, 0, 0],  # 0 black
        [255, 255, 255],  # 1 white
        [255, 255, 0],  # 2 yellow
        [255, 0, 0],  # 3 red
        [0, 0, 0],  # 4 unused
        [0, 0, 255],  # 5 blue
        [0, 180, 0],  # 6 green
    ],
    dtype=np.int16,
)
PALETTE_INDICES = np.array([0, 1, 2, 3, 5, 6], dtype=np.uint8)
PALETTE_NAMES = ("black", "white", "yellow", "red", "blue", "green")

BAYER4X4 = np.array(
    [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]],
    dtype=np.int16,
)

IDENTITY_CURVE = ((0, 0), (255, 255))
