#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <XPowersLib.h>

class PowerService {
 public:
  explicit PowerService(TwoWire& wire);
  bool begin();
  bool available() const { return available_; }
  int batteryPercent();
  bool batteryCharging();

 private:
  XPowersPMU pmu_;
  bool available_ = false;
};
