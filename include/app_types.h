#pragma once

#include <Arduino.h>

enum class WakeReason : uint8_t {
  kColdBoot,
  kBootButton,
  kKeyButton,
  kPcf85063,
  kEspTimer,
  kOther,
};

inline const char* wakeReasonName(WakeReason reason) {
  switch (reason) {
    case WakeReason::kColdBoot:
      return "FIRST / COLD POWER UP";
    case WakeReason::kBootButton:
      return "BOOT BUTTON";
    case WakeReason::kKeyButton:
      return "KEY BUTTON";
    case WakeReason::kPcf85063:
      return "PCF85063 RTC";
    case WakeReason::kEspTimer:
      return "ESP RTC TIMER";
    default:
      return "OTHER RESET";
  }
}

struct AppConfig {
  bool configured = false;
  String albumUrl;
  uint32_t refreshSeconds = 6U * 60U * 60U;
  uint8_t brightness = 100;
  uint8_t contrast = 100;
  uint8_t saturation = 100;
};

constexpr uint8_t kAdjustmentNeutral = 100;
constexpr uint8_t kAdjustmentMaximum = 200;

enum class AppError : uint8_t {
  kNone,
  kWifi,
  kConfigTimeout,
  kAlbum,
  kDownload,
  kDecode,
  kDisplay,
};
