#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <time.h>

class RtcService {
 public:
  explicit RtcService(TwoWire& wire) : wire_(wire) {}

  bool begin();
  bool available() const { return available_; }
  bool clockValid();
  bool readDateTime(struct tm& value);
  bool setFromBuildTime();
  bool setFromUnixTime(time_t value);
  bool scheduleAfter(uint32_t seconds);
  bool clearAlarm();
  bool disableAlarm();
  bool alarmActive();
  bool alarmEnabled();

 private:
  bool readRegisters(uint8_t reg, uint8_t* data, size_t length);
  bool writeRegisters(uint8_t reg, const uint8_t* data, size_t length);
  bool writeRegister(uint8_t reg, uint8_t value);
  int readRegister(uint8_t reg);
  static uint8_t toBcd(uint8_t value);
  static uint8_t fromBcd(uint8_t value);

  TwoWire& wire_;
  bool available_ = false;
};
