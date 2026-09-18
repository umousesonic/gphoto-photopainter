#include "color_lut.h"

#include "color_lut_data.h"

#ifndef COLOR_LUT_HAS_LUMA
#define COLOR_LUT_HAS_LUMA 0
#endif
#ifndef COLOR_LUT_HAS_RED
#define COLOR_LUT_HAS_RED 0
#endif
#ifndef COLOR_LUT_HAS_GREEN
#define COLOR_LUT_HAS_GREEN 0
#endif
#ifndef COLOR_LUT_HAS_BLUE
#define COLOR_LUT_HAS_BLUE 0
#endif

namespace ColorLut {
namespace {
uint8_t clampU8(int value) {
  if (value < 0) return 0;
  if (value > 255) return 255;
  return static_cast<uint8_t>(value);
}
}  // namespace

bool ownsAdjustments() { return kColorLutOwnsAdjustments; }

bool hasCurves() {
  return kColorLutHasLuma || kColorLutHasRed || kColorLutHasGreen ||
         kColorLutHasBlue;
}

uint8_t brightness() { return kColorLutBrightness; }
uint8_t contrast() { return kColorLutContrast; }
uint8_t saturation() { return kColorLutSaturation; }

void applyLumaLut(uint8_t& red, uint8_t& green, uint8_t& blue,
                  const uint8_t* lut) {
  if (lut == nullptr) return;
  const int r = red;
  const int g = green;
  const int b = blue;
  int luma = (77 * r + 150 * g + 29 * b) >> 8;
  if (luma < 0) luma = 0;
  if (luma > 255) luma = 255;
  const int out = lut[luma];
  if (luma == 0) {
    red = green = blue = clampU8(out);
    return;
  }
  red = clampU8((r * out) / luma);
  green = clampU8((g * out) / luma);
  blue = clampU8((b * out) / luma);
}

void applyCurves(uint8_t& red, uint8_t& green, uint8_t& blue) {
#if COLOR_LUT_HAS_LUMA
  applyLumaLut(red, green, blue, kColorLutLuma);
#endif
#if COLOR_LUT_HAS_RED
  red = kColorLutRed[red];
#endif
#if COLOR_LUT_HAS_GREEN
  green = kColorLutGreen[green];
#endif
#if COLOR_LUT_HAS_BLUE
  blue = kColorLutBlue[blue];
#endif
}
}  // namespace ColorLut
