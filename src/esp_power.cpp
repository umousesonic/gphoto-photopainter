#include "esp_power.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_bt.h>
#include <esp_err.h>
#include <esp_private/periph_ctrl.h>
#include <esp_private/sar_periph_ctrl.h>
#include <esp_sleep.h>
#include <soc/soc_caps.h>

#include "board_config.h"

namespace {
const gpio_num_t kHeldLowPins[] = {
    board::kAudioAmpEnable, board::kI2sMclk, board::kI2sBclk, board::kI2sWs,
    board::kI2sDout,        board::kI2sDin,  board::kSdClock, board::kSdMosi,
};

void releaseRadioMemory() {
  const esp_bt_mode_t modes[] = {ESP_BT_MODE_CLASSIC_BT, ESP_BT_MODE_BLE};
  for (esp_bt_mode_t mode : modes) {
    const esp_err_t result = esp_bt_controller_mem_release(mode);
    Serial.printf("[power] BT memory release %d: %s\n", static_cast<int>(mode),
                  esp_err_to_name(result));
  }
}

void disableUnusedPeripherals() {
  sar_periph_ctrl_power_disable();
  periph_module_disable(PERIPH_I2S0_MODULE);
  periph_module_disable(PERIPH_I2S1_MODULE);
  Serial.println("[power] SAR ADC off, I2S0/I2S1 clock-gated");
}

void logDomain(esp_sleep_pd_domain_t domain, esp_sleep_pd_option_t option,
               const char* name) {
  const esp_err_t result = esp_sleep_pd_config(domain, option);
  Serial.printf("[power] sleep domain %s %s: %s\n", name,
                option == ESP_PD_OPTION_ON ? "on" : "off",
                esp_err_to_name(result));
}
}  // namespace

void releaseUnusedPinHolds() {
  for (gpio_num_t pin : kHeldLowPins) {
    gpio_hold_dis(pin);
    if (rtc_gpio_is_valid_gpio(pin)) rtc_gpio_hold_dis(pin);
  }
}

void parkUnusedPins() {
  releaseUnusedPinHolds();
  for (gpio_num_t pin : kHeldLowPins) {
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 0);
    gpio_hold_en(pin);
  }
  Serial.println("[power] amp, I2S, and SD clock/data held low");
}

void prepareEspPower() {
  releaseRadioMemory();
  disableUnusedPeripherals();
  parkUnusedPins();
}

void configureDeepSleepPower() {
  // This IDF forces the SAR block off directly. The older
  // esp_sleep_enable_adc_tsens_monitor() call is not in ESP32-S3 IDF 5.5.
  sar_periph_ctrl_power_disable();
  Serial.println("[power] SAR ADC/TSENS forced off for sleep");

#if SOC_PM_SUPPORT_RTC_PERIPH_PD
  logDomain(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON, "RTC_PERIPH");
#endif
#if SOC_PM_SUPPORT_RTC_SLOW_MEM_PD
  logDomain(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_ON, "RTC_SLOW_MEM");
#endif
#if SOC_PM_SUPPORT_RTC_FAST_MEM_PD
  logDomain(ESP_PD_DOMAIN_RTC_FAST_MEM, ESP_PD_OPTION_OFF, "RTC_FAST_MEM");
#endif
#if !SOC_PM_SUPPORT_RTC_SLOW_MEM_PD && !SOC_PM_SUPPORT_RTC_FAST_MEM_PD
  Serial.println(
      "[power] RTC slow/fast memory domains are fixed on this chip");
#endif
  logDomain(ESP_PD_DOMAIN_XTAL, ESP_PD_OPTION_OFF, "XTAL");
#if SOC_PM_SUPPORT_RC_FAST_PD
  logDomain(ESP_PD_DOMAIN_RC_FAST, ESP_PD_OPTION_OFF, "RC_FAST");
#endif
#if SOC_PM_SUPPORT_VDDSDIO_PD
  logDomain(ESP_PD_DOMAIN_VDDSDIO, ESP_PD_OPTION_OFF, "VDDSDIO");
#endif
#if SOC_PM_SUPPORT_MODEM_PD
  logDomain(ESP_PD_DOMAIN_MODEM, ESP_PD_OPTION_OFF, "MODEM");
#endif

  gpio_deep_sleep_hold_en();
  Serial.println("[power] deep-sleep GPIO hold on");
}
