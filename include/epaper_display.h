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
  bool display(const uint8_t* framebuffer, size_t length);
  bool clear(EpaperColor color);
  bool sleep();
  const char* lastError() const { return lastError_; }

 private:
  bool waitUntilIdle(uint32_t timeoutMs);
  bool reset();
  bool sendCommand(uint8_t command);
  bool sendData(uint8_t data);
  bool sendBuffer(const uint8_t* data, size_t length);
  bool refresh();
  bool transmit(const uint8_t* data, size_t length);
  void setError(const char* error);

  void* spi_ = nullptr;
  bool initialized_ = false;
  const char* lastError_ = "not initialized";
};
