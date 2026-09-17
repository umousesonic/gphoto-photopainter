#include "image_renderer.h"

#include "board_config.h"
#include "color_lut.h"

ImageRenderer* ImageRenderer::active_ = nullptr;

namespace {
struct Rgb {
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

constexpr Rgb kPalette[] = {
    {0, 0, 0},        // black
    {255, 255, 255},  // white
    {255, 255, 0},    // yellow
    {255, 0, 0},      // red
    {0, 0, 0},        // unused panel index 4
    {0, 0, 255},      // blue
    {0, 180, 0},      // green
};

constexpr uint8_t kBayer4x4[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

uint8_t clampColor(int value) {
  return static_cast<uint8_t>(constrain(value, 0, 255));
}
}  // namespace

void ImageRenderer::setAdjustments(uint8_t brightness, uint8_t contrast,
                                   uint8_t saturation) {
  brightness_ = brightness > kAdjustmentMaximum ? kAdjustmentNeutral : brightness;
  contrast_ = contrast > kAdjustmentMaximum ? kAdjustmentNeutral : contrast;
  saturation_ = saturation > kAdjustmentMaximum ? kAdjustmentNeutral : saturation;
}

void ImageRenderer::adjustRgb(uint8_t& red, uint8_t& green, uint8_t& blue,
                              uint8_t brightness, uint8_t contrast,
                              uint8_t saturation) {
  int r = red;
  int g = green;
  int b = blue;
  if (saturation != kAdjustmentNeutral) {
    const int luma = (77 * r + 150 * g + 29 * b) >> 8;
    r = luma + ((r - luma) * static_cast<int>(saturation)) / 100;
    g = luma + ((g - luma) * static_cast<int>(saturation)) / 100;
    b = luma + ((b - luma) * static_cast<int>(saturation)) / 100;
  }
  if (contrast != kAdjustmentNeutral) {
    r = ((r - 128) * static_cast<int>(contrast)) / 100 + 128;
    g = ((g - 128) * static_cast<int>(contrast)) / 100 + 128;
    b = ((b - 128) * static_cast<int>(contrast)) / 100 + 128;
  }
  if (brightness != kAdjustmentNeutral) {
    r = (r * static_cast<int>(brightness)) / 100;
    g = (g * static_cast<int>(brightness)) / 100;
    b = (b * static_cast<int>(brightness)) / 100;
  }
  red = clampColor(r);
  green = clampColor(g);
  blue = clampColor(b);
}

uint8_t ImageRenderer::nearestColor(uint8_t red, uint8_t green, uint8_t blue,
                                    int16_t x, int16_t y) {
  const int dither = (static_cast<int>(kBayer4x4[y & 3][x & 3]) - 8) * 7;
  red = clampColor(red + dither);
  green = clampColor(green + dither);
  blue = clampColor(blue + dither);

  constexpr uint8_t indices[] = {0, 1, 2, 3, 5, 6};
  uint8_t closest = 0;
  uint32_t closestDistance = UINT32_MAX;
  for (uint8_t index : indices) {
    const int dr = static_cast<int>(red) - kPalette[index].r;
    const int dg = static_cast<int>(green) - kPalette[index].g;
    const int db = static_cast<int>(blue) - kPalette[index].b;
    const uint32_t distance = dr * dr + dg * dg + db * db;
    if (distance < closestDistance) {
      closestDistance = distance;
      closest = index;
    }
  }
  return closest;
}

void ImageRenderer::setPixel(int16_t x, int16_t y, uint8_t color) {
  if (x < 0 || y < 0 || x >= board::kDisplayWidth ||
      y >= board::kDisplayHeight) {
    return;
  }
  x = board::kDisplayWidth - 1 - x;
  y = board::kDisplayHeight - 1 - y;
  const size_t index = static_cast<size_t>(y) * (board::kDisplayWidth / 2) +
                       static_cast<size_t>(x / 2);
  if ((x & 1) == 0) {
    framebuffer_[index] = (framebuffer_[index] & 0x0F) | (color << 4);
  } else {
    framebuffer_[index] = (framebuffer_[index] & 0xF0) | (color & 0x0F);
  }
}

int ImageRenderer::drawCallback(JPEGDRAW* draw) {
  if (active_ == nullptr || active_->framebuffer_ == nullptr) return 0;
  const uint16_t* pixels = static_cast<const uint16_t*>(draw->pPixels);
  size_t offset = 0;
  for (int16_t row = 0; row < draw->iHeight; ++row) {
    const int16_t y = draw->y + row;
    for (int16_t column = 0; column < draw->iWidth; ++column, ++offset) {
      const int16_t x = draw->x + column;
      const uint16_t pixel = pixels[offset];
      uint8_t red = static_cast<uint8_t>(((pixel >> 11) & 0x1F) << 3);
      uint8_t green =
          static_cast<uint8_t>(((pixel >> 5) & 0x3F) << 2);
      uint8_t blue = static_cast<uint8_t>((pixel & 0x1F) << 3);
      adjustRgb(red, green, blue, ColorLut::brightness(), ColorLut::contrast(),
                ColorLut::saturation());
      ColorLut::applyCurves(red, green, blue);
      adjustRgb(red, green, blue, active_->brightness_, active_->contrast_,
                active_->saturation_);
      active_->setPixel(x, y, nearestColor(red, green, blue, x, y));
    }
  }
  return 1;
}

bool ImageRenderer::decode(const DownloadedImage& image,
                           uint8_t* framebuffer) {
  lastError_ = "";
  if (image.data == nullptr || image.length == 0 || framebuffer == nullptr) {
    lastError_ = "invalid decoder input";
    return false;
  }
  memset(framebuffer, 0x11, board::kFramebufferBytes);
  framebuffer_ = framebuffer;
  active_ = this;
  if (!decoder_.openRAM(image.data, image.length, drawCallback)) {
    lastError_ = "JPEG open failed";
    active_ = nullptr;
    return false;
  }
  const int width = decoder_.getWidth();
  const int height = decoder_.getHeight();
  if (width != board::kDisplayWidth || height != board::kDisplayHeight) {
    lastError_ = "JPEG is not 800x480";
    decoder_.close();
    active_ = nullptr;
    return false;
  }
  Serial.printf(
      "[image] lut sat=%u contrast=%u brightness=%u curves=%s; "
      "portal sat=%u contrast=%u brightness=%u\n",
      ColorLut::saturation(), ColorLut::contrast(), ColorLut::brightness(),
      ColorLut::hasCurves() ? "on" : "off", active_->saturation_,
      active_->contrast_, active_->brightness_);
  const int result = decoder_.decode(0, 0, 0);
  decoder_.close();
  active_ = nullptr;
  if (result == 0) {
    lastError_ = "JPEG decode failed";
    return false;
  }
  Serial.println("[image] decoded and mapped to six-color framebuffer");
  return true;
}
