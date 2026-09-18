#pragma once

#include <stdint.h>

// Compiled-in color grade from the desktop tuner (include/color_lut_data.h).
// LUT saturation/contrast/brightness and curves run first; portal adjustments
// run after the LUT and before Yliluoma 2 + Blue Noise.
namespace ColorLut {
bool ownsAdjustments();
bool hasCurves();
uint8_t brightness();
uint8_t contrast();
uint8_t saturation();
void applyCurves(uint8_t& red, uint8_t& green, uint8_t& blue);
void applyLumaLut(uint8_t& red, uint8_t& green, uint8_t& blue, const uint8_t* lut);
}  // namespace ColorLut
