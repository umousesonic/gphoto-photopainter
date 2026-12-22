#include "wake_manager.h"

#include <algorithm>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>

#include "board_config.h"
#include "esp_power.h"

void WakeManager::claimDigitalPins() {
  releaseUnusedPinHolds();
  const gpio_num_t pins[] = {board::kBootButton, board::kKeyButton,
                             board::kRtcInterrupt};
  for (gpio_num_t pin : pins) {
    if (rtc_gpio_is_valid_gpio(pin)) {
      rtc_gpio_hold_dis(pin);
      rtc_gpio_deinit(pin);
    }
    gpio_reset_pin(pin);
  }

  gpio_config_t conf = {};
  conf.intr_type = GPIO_INTR_DISABLE;
  conf.mode = GPIO_MODE_INPUT;
  conf.pin_bit_mask = (1ULL << board::kBootButton) |
                      (1ULL << board::kKeyButton) |
                      (1ULL << board::kRtcInterrupt);
  conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  conf.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&conf);

  pinMode(board::kBootButton, INPUT_PULLUP);
  pinMode(board::kKeyButton, INPUT_PULLUP);
  pinMode(board::kRtcInterrupt, INPUT_PULLUP);
  parkUnusedPins();
}

bool WakeManager::pinLow(gpio_num_t pin) {
  return gpio_get_level(pin) == 0;
}

WakeReason WakeManager::classify() const {
  const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  Serial.printf("[wake] raw cause=%d", static_cast<int>(cause));
  if (cause == ESP_SLEEP_WAKEUP_EXT1) {
    const uint64_t pins = esp_sleep_get_ext1_wakeup_status();
    Serial.printf(", EXT1 mask=0x%llX\n",
                  static_cast<unsigned long long>(pins));
    claimDigitalPins();
    if (pins & (1ULL << board::kBootButton)) return WakeReason::kBootButton;
    if (pins & (1ULL << board::kKeyButton)) return WakeReason::kKeyButton;
    if (pins & (1ULL << board::kRtcInterrupt)) return WakeReason::kPcf85063;
    return WakeReason::kOther;
  }
  Serial.println();
  claimDigitalPins();
  if (cause == ESP_SLEEP_WAKEUP_TIMER) return WakeReason::kEspTimer;

  delay(10);
  if (pinLow(board::kBootButton)) return WakeReason::kBootButton;
  if (pinLow(board::kKeyButton)) return WakeReason::kKeyButton;
  return cause == ESP_SLEEP_WAKEUP_UNDEFINED ? WakeReason::kColdBoot
                                              : WakeReason::kOther;
}

bool WakeManager::configureExt1(bool includeRtc) {
  pinMode(board::kBootButton, INPUT_PULLUP);
  pinMode(board::kKeyButton, INPUT_PULLUP);
  pinMode(board::kRtcInterrupt, INPUT_PULLUP);

  uint64_t mask = (1ULL << board::kBootButton) |
                  (1ULL << board::kKeyButton);
  if (includeRtc) mask |= 1ULL << board::kRtcInterrupt;

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  const esp_err_t result =
      esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  if (result != ESP_OK) {
    Serial.printf("[sleep] EXT1 setup failed: %s\n", esp_err_to_name(result));
    return false;
  }
  ext1Mask_ = mask;
  Serial.printf("[sleep] EXT1 mask=0x%llX, levels BOOT=%d KEY=%d RTC=%d\n",
                static_cast<unsigned long long>(mask),
                pinLow(board::kBootButton) ? 0 : 1,
                pinLow(board::kKeyButton) ? 0 : 1,
                pinLow(board::kRtcInterrupt) ? 0 : 1);

  for (gpio_num_t pin :
       {board::kBootButton, board::kKeyButton, board::kRtcInterrupt}) {
    rtc_gpio_pulldown_dis(pin);
    rtc_gpio_pullup_en(pin);
  }
  return true;
}

bool WakeManager::armButtonsOnly() {
  Serial.println("[sleep] armed Boot/Key only; periodic wake disabled");
  return configureExt1(false);
}

bool WakeManager::armButtonsWithRtc() {
  Serial.println("[sleep] armed Boot/Key with existing RTC alarm");
  return configureExt1(true);
}

bool WakeManager::armPeriodic(uint32_t seconds, RtcService& rtc) {
  bool rtcArmed = false;
#if WAKE_PRIMARY_PCF85063
  rtcArmed = rtc.scheduleAfter(seconds);
  if (!rtcArmed) Serial.println("[sleep] PCF85063 alarm could not be armed");
#endif
  if (!configureExt1(rtcArmed)) return false;

#if WAKE_ENABLE_ESP_TIMER_BACKUP
  uint32_t timerSeconds = seconds;
#if WAKE_PRIMARY_PCF85063
  if (rtcArmed) timerSeconds += std::max<uint32_t>(30, seconds / 10);
#endif
  const esp_err_t timerResult = esp_sleep_enable_timer_wakeup(
      static_cast<uint64_t>(timerSeconds) * 1000000ULL);
  if (timerResult != ESP_OK) {
    Serial.printf("[sleep] timer setup failed: %s\n",
                  esp_err_to_name(timerResult));
    return rtcArmed;
  }
  Serial.printf("[sleep] ESP timer armed for %u sec%s\n",
                static_cast<unsigned>(timerSeconds),
                rtcArmed ? " (backup)" : "");
  return true;
#else
  return rtcArmed;
#endif
}

const char* WakeManager::schedulerName() const {
#if WAKE_PRIMARY_PCF85063 && WAKE_ENABLE_ESP_TIMER_BACKUP
  return "PCF85063 + ESP BACKUP";
#elif WAKE_PRIMARY_PCF85063
  return "PCF85063";
#else
  return "ESP RTC TIMER";
#endif
}

[[noreturn]] void WakeManager::enterDeepSleep() {
  Serial.flush();
  const uint32_t releaseDeadline = millis() + 3000;
  while (pinLow(board::kBootButton) || pinLow(board::kKeyButton)) {
    if (static_cast<int32_t>(millis() - releaseDeadline) >= 0) {
      uint64_t safeMask = ext1Mask_;
      if (pinLow(board::kBootButton)) {
        safeMask &= ~(1ULL << board::kBootButton);
      }
      if (pinLow(board::kKeyButton)) {
        safeMask &= ~(1ULL << board::kKeyButton);
      }
      esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
      if (safeMask == 0 ||
          esp_sleep_enable_ext1_wakeup_io(safeMask,
                                          ESP_EXT1_WAKEUP_ANY_LOW) != ESP_OK) {
        Serial.println("[sleep] held-pin wake mask could not be made safe");
        while (true) delay(1000);
      }
      Serial.println("[sleep] excluded held button from this sleep cycle");
      break;
    }
    delay(20);
  }
  delay(100);
  configureDeepSleepPower();
  esp_deep_sleep_start();
  abort();
}
