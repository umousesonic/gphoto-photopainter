#pragma once

#include <JPEGDEC.h>

#include "app_types.h"
#include "google_album.h"

class ImageRenderer {
 public:
  void setAdjustments(uint8_t brightness, uint8_t contrast, uint8_t saturation);
  bool decode(const DownloadedImage& image, uint8_t* framebuffer);
  const String& lastError() const { return lastError_; }
  static void adjustRgb(uint8_t& red, uint8_t& green, uint8_t& blue,
                        uint8_t brightness, uint8_t contrast,
                        uint8_t saturation);

 private:
  static int drawCallback(JPEGDRAW* draw);
  static uint8_t nearestColor(uint8_t red, uint8_t green, uint8_t blue,
                              int16_t x, int16_t y);
  void setPixel(int16_t x, int16_t y, uint8_t color);

  static ImageRenderer* active_;
  JPEGDEC decoder_;
  uint8_t* framebuffer_ = nullptr;
  uint8_t brightness_ = kAdjustmentNeutral;
  uint8_t contrast_ = kAdjustmentNeutral;
  uint8_t saturation_ = kAdjustmentNeutral;
  String lastError_;
};
