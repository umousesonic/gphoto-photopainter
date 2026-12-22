#include "rtc_service.h"

#include <driver/gpio.h>

#include "board_config.h"

namespace {
constexpr uint8_t kControl1 = 0x00;
constexpr uint8_t kControl2 = 0x01;
constexpr uint8_t kRam = 0x03;
constexpr uint8_t kSeconds = 0x04;
constexpr uint8_t kAlarmSeconds = 0x0B;
constexpr uint8_t kStopBit = 1U << 5;
constexpr uint8_t kOscillatorStopFlag = 1U << 7;
constexpr uint8_t kAlarmInterruptEnable = 1U << 7;
constexpr uint8_t kAlarmFlag = 1U << 6;
constexpr uint8_t kClockOutMask = 0x07;
constexpr uint8_t kClockOutOff = 0x07;
}  // namespace

uint8_t RtcService::toBcd(uint8_t value) {
  return static_cast<uint8_t>((value / 10U) << 4U) | (value % 10U);
}

uint8_t RtcService::fromBcd(uint8_t value) {
  return static_cast<uint8_t>((value >> 4U) * 10U + (value & 0x0F));
}

bool RtcService::writeRegisters(uint8_t reg, const uint8_t* data,
                                size_t length) {
  wire_.beginTransmission(board::kPcf85063Address);
  wire_.write(reg);
  wire_.write(data, length);
  return wire_.endTransmission() == 0;
}

bool RtcService::readRegisters(uint8_t reg, uint8_t* data, size_t length) {
  wire_.beginTransmission(board::kPcf85063Address);
  wire_.write(reg);
  if (wire_.endTransmission(false) != 0) return false;
  if (wire_.requestFrom(board::kPcf85063Address,
                        static_cast<uint8_t>(length)) != length) {
    return false;
  }
  for (size_t i = 0; i < length; ++i) data[i] = wire_.read();
  return true;
}

bool RtcService::writeRegister(uint8_t reg, uint8_t value) {
  return writeRegisters(reg, &value, 1);
}

int RtcService::readRegister(uint8_t reg) {
  uint8_t value = 0;
  return readRegisters(reg, &value, 1) ? value : -1;
}

bool RtcService::begin() {
  const int ram = readRegister(kRam);
  if (ram < 0) {
    Serial.println("[rtc] PCF85063 not detected at 0x51");
    return false;
  }
  int control = readRegister(kControl1);
  if (control < 0) return false;
  control &= ~kStopBit;
  available_ = writeRegister(kControl1, static_cast<uint8_t>(control));
  const int control2 = readRegister(kControl2);
  if (control2 >= 0) {
    const uint8_t clockOutOff = static_cast<uint8_t>(
        (static_cast<uint8_t>(control2) & ~kClockOutMask & ~kAlarmFlag) |
        kClockOutOff);
    if (!writeRegister(kControl2, clockOutOff)) available_ = false;
  }
  pinMode(board::kRtcInterrupt, INPUT_PULLUP);
  Serial.printf("[rtc] PCF85063 %s, INT GPIO %d\n",
                available_ ? "ready" : "start failed", board::kRtcInterrupt);
  return available_;
}

bool RtcService::clockValid() {
  const int seconds = readRegister(kSeconds);
  return seconds >= 0 && (seconds & kOscillatorStopFlag) == 0;
}

bool RtcService::readDateTime(struct tm& value) {
  uint8_t data[7] = {};
  if (!readRegisters(kSeconds, data, sizeof(data))) return false;
  if ((data[0] & kOscillatorStopFlag) != 0) return false;
  value = {};
  value.tm_sec = fromBcd(data[0] & 0x7F);
  value.tm_min = fromBcd(data[1] & 0x7F);
  value.tm_hour = fromBcd(data[2] & 0x3F);
  value.tm_mday = fromBcd(data[3] & 0x3F);
  value.tm_wday = fromBcd(data[4] & 0x07);
  value.tm_mon = fromBcd(data[5] & 0x1F) - 1;
  value.tm_year = fromBcd(data[6]) + 100;
  value.tm_isdst = 0;
  if (value.tm_sec > 59 || value.tm_min > 59 || value.tm_hour > 23 ||
      value.tm_mday < 1 || value.tm_mday > 31 || value.tm_mon < 0 ||
      value.tm_mon > 11 || value.tm_wday > 6) {
    return false;
  }
  return true;
}

bool RtcService::setFromUnixTime(time_t unixTime) {
  struct tm value = {};
  gmtime_r(&unixTime, &value);
  const uint8_t data[7] = {
      toBcd(value.tm_sec),  toBcd(value.tm_min), toBcd(value.tm_hour),
      toBcd(value.tm_mday), toBcd(value.tm_wday),
      toBcd(value.tm_mon + 1), toBcd((value.tm_year + 1900) % 100)};
  return writeRegisters(kSeconds, data, sizeof(data));
}

bool RtcService::setFromBuildTime() {
  static const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char monthName[4] = {};
  int day = 1;
  int year = 2024;
  int hour = 0;
  int minute = 0;
  int second = 0;
  if (sscanf(__DATE__, "%3s %d %d", monthName, &day, &year) != 3 ||
      sscanf(__TIME__, "%d:%d:%d", &hour, &minute, &second) != 3) {
    return false;
  }
  const char* monthPosition = strstr(months, monthName);
  if (monthPosition == nullptr) return false;
  struct tm value = {};
  value.tm_year = year - 1900;
  value.tm_mon = static_cast<int>((monthPosition - months) / 3);
  value.tm_mday = day;
  value.tm_hour = hour;
  value.tm_min = minute;
  value.tm_sec = second;
  value.tm_isdst = 0;
  const time_t unixTime = mktime(&value);
  Serial.println("[rtc] clock initialized from firmware build time");
  return setFromUnixTime(unixTime);
}

bool RtcService::clearAlarm() {
  int control = readRegister(kControl2);
  if (control < 0) return false;
  control &= ~kAlarmFlag;
  return writeRegister(kControl2, static_cast<uint8_t>(control));
}

bool RtcService::disableAlarm() {
  int control = readRegister(kControl2);
  if (control < 0) return false;
  control &= ~(kAlarmInterruptEnable | kAlarmFlag);
  return writeRegister(kControl2, static_cast<uint8_t>(control));
}

bool RtcService::alarmActive() {
  const int control = readRegister(kControl2);
  return control >= 0 && (control & kAlarmFlag) != 0;
}

bool RtcService::alarmEnabled() {
  const int control = readRegister(kControl2);
  return control >= 0 && (control & kAlarmInterruptEnable) != 0;
}

bool RtcService::scheduleAfter(uint32_t seconds) {
  if (!available_) return false;
  struct tm now = {};
  if (!readDateTime(now)) return false;
  time_t target = mktime(&now);
  if (target == static_cast<time_t>(-1)) return false;
  Serial.printf("[rtc] current UTC %04d-%02d-%02d %02d:%02d:%02d\n",
                now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
                now.tm_hour, now.tm_min, now.tm_sec);
  target += seconds;
  struct tm alarm = {};
  gmtime_r(&target, &alarm);

  const uint8_t registers[5] = {
      toBcd(alarm.tm_sec), toBcd(alarm.tm_min), toBcd(alarm.tm_hour),
      toBcd(alarm.tm_mday), 0x80};
  if (!writeRegisters(kAlarmSeconds, registers, sizeof(registers)) ||
      !clearAlarm()) {
    return false;
  }
  int control = readRegister(kControl2);
  if (control < 0) return false;
  control |= kAlarmInterruptEnable;
  if (!writeRegister(kControl2, static_cast<uint8_t>(control))) return false;

  uint8_t readback[5] = {};
  const int controlReadback = readRegister(kControl2);
  if (!readRegisters(kAlarmSeconds, readback, sizeof(readback)) ||
      controlReadback < 0 ||
      memcmp(registers, readback, sizeof(registers)) != 0 ||
      (controlReadback & kAlarmInterruptEnable) == 0) {
    Serial.println("[rtc] alarm register readback verification failed");
    disableAlarm();
    return false;
  }
  if (gpio_get_level(board::kRtcInterrupt) == 0) {
    Serial.println("[rtc] GPIO6 remained LOW after clearing/arming alarm");
    disableAlarm();
    return false;
  }
  Serial.printf(
      "[rtc] verified alarm +%u sec, target UTC %04d-%02d-%02d %02d:%02d:%02d\n",
      static_cast<unsigned>(seconds), alarm.tm_year + 1900,
      alarm.tm_mon + 1, alarm.tm_mday, alarm.tm_hour, alarm.tm_min,
      alarm.tm_sec);
  return true;
}
