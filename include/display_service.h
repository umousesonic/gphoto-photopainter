#pragma once

#include <Adafruit_GFX.h>

#include "app_types.h"
#include "epaper_display.h"

class PackedEpaperCanvas : public Adafruit_GFX {
 public:
  explicit PackedEpaperCanvas(uint8_t* framebuffer);
  void drawPixel(int16_t x, int16_t y, uint16_t color) override;
  void clear(EpaperColor color);
  uint8_t* data() const { return framebuffer_; }

 private:
  uint8_t* framebuffer_;
};

class DisplayService {
 public:
  bool begin();
  bool showStage1();
  bool showWakeTest(WakeReason reason, uint32_t count,
                    const char* scheduler);
  bool showMessage(const char* title, const String& line1 = "",
                   const String& line2 = "", const String& line3 = "");
  bool showFramebuffer();
  bool sleepPanel();
  uint8_t* framebuffer() const { return framebuffer_; }
  const char* lastError() const { return display_.lastError(); }

 private:
  void drawHeader(const char* title);
  void drawWrapped(const String& text, int16_t y, uint8_t size = 2);

  EpaperDisplay display_;
  uint8_t* framebuffer_ = nullptr;
  PackedEpaperCanvas* canvas_ = nullptr;
};
