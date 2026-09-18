#pragma once

#include <Arduino.h>

#include "app_types.h"
#include "rtc_service.h"

class WakeManager {
 public:
  static void claimDigitalPins();
  static bool pinLow(gpio_num_t pin);
  WakeReason classify() const;
  bool armPeriodic(uint32_t seconds, RtcService& rtc);
  bool armButtonsOnly();
  bool armButtonsWithRtc();
  [[noreturn]] void enterDeepSleep();
  const char* schedulerName() const;

 private:
  bool configureExt1(bool includeRtc);
  uint64_t ext1Mask_ = 0;
};
