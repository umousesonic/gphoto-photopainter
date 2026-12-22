#pragma once

#include <Arduino.h>

namespace board {
constexpr gpio_num_t kBootButton = GPIO_NUM_0;
constexpr gpio_num_t kKeyButton = GPIO_NUM_4;
constexpr gpio_num_t kRtcInterrupt = GPIO_NUM_6;
constexpr gpio_num_t kAudioAmpEnable = GPIO_NUM_7;

constexpr gpio_num_t kI2sMclk = GPIO_NUM_14;
constexpr gpio_num_t kI2sBclk = GPIO_NUM_15;
constexpr gpio_num_t kI2sWs = GPIO_NUM_16;
constexpr gpio_num_t kI2sDout = GPIO_NUM_17;
constexpr gpio_num_t kI2sDin = GPIO_NUM_18;

constexpr gpio_num_t kSdClock = GPIO_NUM_39;
constexpr gpio_num_t kSdMosi = GPIO_NUM_41;

constexpr gpio_num_t kEpaperDc = GPIO_NUM_8;
constexpr gpio_num_t kEpaperCs = GPIO_NUM_9;
constexpr gpio_num_t kEpaperSck = GPIO_NUM_10;
constexpr gpio_num_t kEpaperMosi = GPIO_NUM_11;
constexpr gpio_num_t kEpaperReset = GPIO_NUM_12;
constexpr gpio_num_t kEpaperBusy = GPIO_NUM_13;

constexpr int kI2cSda = 47;
constexpr int kI2cScl = 48;
constexpr uint8_t kPcf85063Address = 0x51;
constexpr uint8_t kAxp2101Address = 0x34;

constexpr uint16_t kDisplayWidth = 800;
constexpr uint16_t kDisplayHeight = 480;
constexpr size_t kFramebufferBytes =
    static_cast<size_t>(kDisplayWidth) * kDisplayHeight / 2;
}  // namespace board

#ifndef APP_NETWORK_TEST
#define APP_NETWORK_TEST 0
#endif

#ifndef APP_PARTIAL_TEST
#define APP_PARTIAL_TEST 0
#endif

#ifndef APP_COUNTER_TEST
#define APP_COUNTER_TEST 0
#endif

#ifndef APP_STAGE
#define APP_STAGE 1
#endif

#ifndef WAKE_PRIMARY_PCF85063
#define WAKE_PRIMARY_PCF85063 1
#endif

#ifndef WAKE_ENABLE_ESP_TIMER_BACKUP
#define WAKE_ENABLE_ESP_TIMER_BACKUP 1
#endif
