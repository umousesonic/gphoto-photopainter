#include "power_service.h"

#include "board_config.h"

namespace {
constexpr uint8_t kShtc3Address = 0x70;
constexpr uint8_t kShtc3SleepCommand[] = {0xB0, 0x98};
}  // namespace

PowerService::PowerService(TwoWire& wire)
    : wire_(wire),
      pmu_(wire, board::kI2cSda, board::kI2cScl, board::kAxp2101Address) {}

bool PowerService::begin() {
  available_ = pmu_.init();
  if (!available_) {
    Serial.println("[power] AXP2101 not detected; continuing for USB-powered test");
    return false;
  }

  pmu_.setPowerKeyPressOffTime(XPOWERS_POWEROFF_4S);
  pmu_.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);
  pmu_.setChargingLedMode(XPOWERS_CHG_LED_OFF);
  pmu_.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V1);
  pmu_.setButtonBatteryChargeVoltage(3300);
  pmu_.enableButtonBatteryCharge();

  pmu_.setDC1Voltage(3300);
  pmu_.enableDC1();
  pmu_.setALDO3Voltage(3300);
  pmu_.enableALDO3();
  panelRail(true);
  disableUnusedRails();

  pmu_.enableBattDetection();
  pmu_.enableBattVoltageMeasure();
  pmu_.enableTSPinMeasure();
  pmu_.disableVbusVoltageMeasure();
  pmu_.disableSystemVoltageMeasure();
  pmu_.disableTemperatureMeasure();
  sleepEnvironmentSensor();
  Serial.println("[power] AXP2101 initialized");
  return true;
}

bool PowerService::panelRail(bool on) {
  if (!available_) return false;
  bool ok = false;
  if (on) {
    pmu_.setALDO4Voltage(3300);
    ok = pmu_.enableALDO4();
    delay(10);
  } else {
    ok = pmu_.disableALDO4();
  }
  Serial.printf("[power] ALDO4 EPD_VCC %s: %s\n", on ? "on" : "off",
                ok ? "ok" : "fail");
  return ok;
}

void PowerService::disableUnusedRails() {
  pmu_.disableDC2();
  pmu_.disableDC3();
  pmu_.disableDC4();
  pmu_.disableDC5();
  pmu_.disableALDO1();
  pmu_.disableALDO2();
  pmu_.disableBLDO1();
  pmu_.disableBLDO2();
  pmu_.disableCPUSLDO();
  Serial.println("[power] unused DCDC/LDO rails off; DCDC1 and ALDO3 stay on");
}

void PowerService::sleepEnvironmentSensor() {
  wire_.beginTransmission(kShtc3Address);
  wire_.write(kShtc3SleepCommand, sizeof(kShtc3SleepCommand));
  const uint8_t error = wire_.endTransmission();
  Serial.printf("[power] SHTC3 sleep: %s\n", error == 0 ? "ok" : "absent");
}

int PowerService::batteryPercent() {
  if (!available_) return -1;
  const int percent = pmu_.getBatteryPercent();
  if (percent < 0) return -1;
  return percent > 100 ? 100 : percent;
}

bool PowerService::batteryCharging() {
  return available_ && pmu_.isCharging();
}
