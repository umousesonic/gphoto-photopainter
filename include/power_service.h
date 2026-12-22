#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <XPowersLib.h>

class PowerService {
 public:
  explicit PowerService(TwoWire& wire);
  bool begin();
  bool panelRail(bool on);
  bool available() const { return available_; }
  int batteryPercent();
  bool batteryCharging();

 private:
  void sleepEnvironmentSensor();
  void disableUnusedRails();
  TwoWire& wire_;
  XPowersPMU pmu_;
  bool available_ = false;
};
