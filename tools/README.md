# PhotoPainter color tuner

Desktop GUI for building a compact e-paper color preset. It fetches a public
Google Photos URL the same way the firmware does, then live-previews six-color
Yliluoma 2 + Blue Noise dithering while you edit brightness, saturation,
contrast, and curves.

```sh
pip install -r tools/requirements.txt
python -m tools.color_tuner
```

Paste a `photos.app.goo.gl`, `photos.google.com/share`, or direct
`lh3.googleusercontent.com` URL and click Load. The right pane is an
as-on-device preview using the firmware's Yliluoma 2 + Blue Noise path and
GooDisplay measured colors. Click that preview for a 1:1 pixel crop; click
again to fit. Open file is available for offline JPEGs; they are
cover-cropped to 800×480 like Google's `=w800-h480-c`.

Save a `.json` preset to keep editing, or a `.pplut` binary for the repo. An
identity preset is 28 bytes; extra curve points add two bytes each.

## Install into firmware

The firmware compiles `include/color_lut_data.h` and applies it after JPEG
decode, before Yliluoma 2 + Blue Noise (OpenDithering: GooDisplay Spectra 6,
OKLab full). The preview uses measured panel colors, not ideal RGB.

LUT saturation → LUT contrast → LUT brightness → luma/RGB curves →
portal saturation → portal contrast → portal brightness → dither

Portal values of 100 leave the LUT result unchanged. Use the portal to tweak
the baked LUT without rebuilding.

From the GUI, click **Install into firmware**. Or from the command line:

```sh
python -m tools.color_tuner.embed path/to/preset.json
python -m tools.color_tuner.embed --identity
```

Then rebuild and flash, for example `pio run -e release -t upload`.
