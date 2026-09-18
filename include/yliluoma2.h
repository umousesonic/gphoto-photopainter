#pragma once

#include <stdint.h>

// Yliluoma 2 + Blue Noise for Spectra 6, matching OpenDithering
// (https://github.com/GuySie/opendithering):
//   Device preset: Waveshare PhotoPainter (E6) 800x480
//   Panel: Spectra 6
//   Calibration: GooDisplay (GDEP133C02 datasheet Lab, D65/2°)
//   Color matching: OKLab (full) — nearest color in OKLab
//   Local variance: no effect on this ordered algorithm (same as upstream)
namespace Yliluoma2 {
bool begin();
void end();
uint8_t pixel(uint8_t red, uint8_t green, uint8_t blue, int16_t x, int16_t y);
}  // namespace Yliluoma2
