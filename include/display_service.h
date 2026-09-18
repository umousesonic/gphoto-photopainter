#pragma once

#include <Adafruit_GFX.h>

#include "app_types.h"
#include "epaper_display.h"

constexpr int16_t kStatusBarHeight = 20;

struct StatusBarInfo {
  String timeText = "--:--";
  String wifiText = "Wi-Fi  OFF";
  String photoText = "-/-";
  int batteryPercent = -1;
  bool charging = false;
};

inline EpaperColor statusBarBatteryColor(int percent) {
  if (percent < 20) return EpaperColor::kRed;
  if (percent < 40) return EpaperColor::kYellow;
  return EpaperColor::kGreen;
}

class PackedEpaperCanvas : public Adafruit_GFX {
 public:
  explicit PackedEpaperCanvas(uint8_t* framebuffer);
  void drawPixel(int16_t x, int16_t y, uint16_t color) override;
  uint8_t getColor(int16_t x, int16_t y) const;
  void clear(EpaperColor color);
  uint8_t* data() const { return framebuffer_; }

 private:
  uint8_t* framebuffer_;
};

void drawStatusBar(PackedEpaperCanvas& canvas, const StatusBarInfo& info);

class DisplayService {
 public:
  bool begin();
  bool showStage1();
  bool showWakeTest(WakeReason reason, uint32_t count,
                    const char* scheduler);
  bool showMessage(const char* title, const String& line1 = "",
                   const String& line2 = "", const String& line3 = "");
  bool showStatusBar(const StatusBarInfo& info);
  bool showPartialDemoBackground();
  bool showCounterBackground();
  bool writeCounter(uint32_t count);
  bool refreshLastPartial();
  bool showFramebuffer(bool powerOff = true);
  bool sleepPanel();
  uint8_t* framebuffer() const { return framebuffer_; }
  const char* lastError() const { return display_.lastError(); }

 private:
  void drawHeader(const char* title);
  void drawWrapped(const String& text, int16_t y, uint8_t size = 2,
                   int16_t maxY = -1);
  void drawUiMessage(const char* title, const String& line1,
                     const String& line2, const String& line3);
  void drawCounterDigits(uint32_t count);
  bool showUiOverlay();

  EpaperDisplay display_;
  uint8_t* framebuffer_ = nullptr;
  PackedEpaperCanvas* canvas_ = nullptr;
  uint8_t partialUpdates_ = 0;
};
