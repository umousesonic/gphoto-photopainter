#include "power_service.h"

#include "board_config.h"

PowerService::PowerService(TwoWire& wire)
    : pmu_(wire, board::kI2cSda, board::kI2cScl, board::kAxp2101Address) {}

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
  pmu_.setALDO4Voltage(3300);
  pmu_.enableALDO4();
  pmu_.enableBattDetection();
  pmu_.enableBattVoltageMeasure();
  Serial.println("[power] AXP2101 initialized");
  return true;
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
