#pragma once

#include <Arduino.h>

#include "board_config.h"

enum class EpaperColor : uint8_t {
  kBlack = 0x0,
  kWhite = 0x1,
  kYellow = 0x2,
  kRed = 0x3,
  kBlue = 0x5,
  kGreen = 0x6,
};

class EpaperDisplay {
 public:
  bool begin();
  bool display(const uint8_t* framebuffer, size_t length,
               bool powerOff = true);
  // Native panel coordinates; x and width are aligned to even pixels (4bpp).
  // 0x10 writes SRAM only. 0x12 is the pixel-push (DRF). refresh=false skips
  // 0x12. fast=true uses Good Display's short OTP LUT before that 0x12.
  bool displayPartial(const uint8_t* framebuffer, int16_t x, int16_t y,
                      int16_t width, int16_t height, bool refresh = true,
                      bool fast = false);
  bool refreshPartial();
  bool refreshFast();
  bool clear(EpaperColor color);
  bool sleep();
  const char* lastError() const { return lastError_; }

 private:
  bool waitUntilIdle(uint32_t timeoutMs);
  bool reset();
  bool sendCommand(uint8_t command);
  bool sendData(uint8_t data);
  bool sendBuffer(const uint8_t* data, size_t length);
  bool alignPartialWindow(int16_t& x, int16_t& y, int16_t& width,
                          int16_t& height);
  bool setPartialWindow(int16_t x, int16_t y, int16_t width, int16_t height);
  bool writePartial(const uint8_t* framebuffer, int16_t x, int16_t y,
                    int16_t width, int16_t height);
  bool armFastLut();
  bool disarmFastLut();
  bool powerOn();
  bool powerOff();
  bool refresh(bool powerOffAfter = true);
  bool transmit(const uint8_t* data, size_t length);
  void setError(const char* error);
  void releaseSleepHolds();
  void parkPinsForSleep();

  void* spi_ = nullptr;
  bool initialized_ = false;
  bool powered_ = false;
  bool fastLut_ = false;
  int16_t winX_ = 0;
  int16_t winY_ = 0;
  int16_t winW_ = 0;
  int16_t winH_ = 0;
  const char* lastError_ = "not initialized";
};
