#include "epaper_display.h"

#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <driver/spi_master.h>
#include <esp_err.h>

namespace {
constexpr spi_host_device_t kSpiHost = SPI3_HOST;
constexpr uint32_t kBusyTimeoutMs = 45000;
constexpr uint32_t kFastLutTimeoutMs = 8000;
constexpr size_t kChunkBytes = 5000;
}  // namespace

void EpaperDisplay::setError(const char* error) {
  lastError_ = error;
  Serial.printf("[epaper] %s\n", error);
}

bool EpaperDisplay::transmit(const uint8_t* data, size_t length) {
  if (spi_ == nullptr || data == nullptr || length == 0) {
    setError("invalid SPI transfer");
    return false;
  }
  spi_transaction_t transaction = {};
  transaction.length = length * 8;
  transaction.tx_buffer = data;
  const esp_err_t result = spi_device_polling_transmit(
      static_cast<spi_device_handle_t>(spi_), &transaction);
  if (result != ESP_OK) {
    setError(esp_err_to_name(result));
    return false;
  }
  return true;
}

bool EpaperDisplay::sendCommand(uint8_t command) {
  gpio_set_level(board::kEpaperDc, 0);
  gpio_set_level(board::kEpaperCs, 0);
  const bool ok = transmit(&command, 1);
  gpio_set_level(board::kEpaperCs, 1);
  return ok;
}

bool EpaperDisplay::sendData(uint8_t data) {
  gpio_set_level(board::kEpaperDc, 1);
  gpio_set_level(board::kEpaperCs, 0);
  const bool ok = transmit(&data, 1);
  gpio_set_level(board::kEpaperCs, 1);
  return ok;
}

bool EpaperDisplay::sendBuffer(const uint8_t* data, size_t length) {
  gpio_set_level(board::kEpaperDc, 1);
  gpio_set_level(board::kEpaperCs, 0);
  bool ok = true;
  for (size_t offset = 0; ok && offset < length; offset += kChunkBytes) {
    ok = transmit(data + offset, min(kChunkBytes, length - offset));
  }
  gpio_set_level(board::kEpaperCs, 1);
  return ok;
}

bool EpaperDisplay::waitUntilIdle(uint32_t timeoutMs) {
  const uint32_t started = millis();
  while (gpio_get_level(board::kEpaperBusy) == 0) {
    if (millis() - started >= timeoutMs) {
      setError("BUSY timeout");
      return false;
    }
    delay(10);
  }
  return true;
}

bool EpaperDisplay::reset() {
  gpio_set_level(board::kEpaperReset, 1);
  delay(50);
  gpio_set_level(board::kEpaperReset, 0);
  delay(20);
  gpio_set_level(board::kEpaperReset, 1);
  delay(50);
  return waitUntilIdle(kBusyTimeoutMs);
}

void EpaperDisplay::releaseSleepHolds() {
  const gpio_num_t pins[] = {
      board::kEpaperDc,    board::kEpaperCs,   board::kEpaperSck,
      board::kEpaperMosi,  board::kEpaperReset, board::kEpaperBusy};
  for (gpio_num_t pin : pins) {
    gpio_hold_dis(pin);
    if (rtc_gpio_is_valid_gpio(pin)) rtc_gpio_hold_dis(pin);
  }
}

void EpaperDisplay::parkPinsForSleep() {
  if (spi_ != nullptr) {
    spi_bus_remove_device(static_cast<spi_device_handle_t>(spi_));
    spi_ = nullptr;
  }
  const esp_err_t freed = spi_bus_free(kSpiHost);
  if (freed != ESP_OK && freed != ESP_ERR_INVALID_STATE) {
    Serial.printf("[epaper] SPI release: %s\n", esp_err_to_name(freed));
  }

  const gpio_num_t outputs[] = {board::kEpaperDc, board::kEpaperCs,
                                board::kEpaperSck, board::kEpaperMosi,
                                board::kEpaperReset};
  for (gpio_num_t pin : outputs) {
    gpio_hold_dis(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 0);
    gpio_hold_en(pin);
  }
  gpio_hold_dis(board::kEpaperBusy);
  gpio_set_direction(board::kEpaperBusy, GPIO_MODE_INPUT);
  gpio_set_pull_mode(board::kEpaperBusy, GPIO_PULLDOWN_ONLY);
  gpio_hold_en(board::kEpaperBusy);
  Serial.println("[epaper] SPI released; bus pins held low");
}

bool EpaperDisplay::begin() {
  releaseSleepHolds();
  gpio_config_t outputs = {};
  outputs.pin_bit_mask = (1ULL << board::kEpaperReset) |
                         (1ULL << board::kEpaperDc) |
                         (1ULL << board::kEpaperCs);
  outputs.mode = GPIO_MODE_OUTPUT;
  outputs.pull_up_en = GPIO_PULLUP_ENABLE;
  if (gpio_config(&outputs) != ESP_OK) {
    setError("GPIO output setup failed");
    return false;
  }

  gpio_config_t busy = {};
  busy.pin_bit_mask = 1ULL << board::kEpaperBusy;
  busy.mode = GPIO_MODE_INPUT;
  busy.pull_up_en = GPIO_PULLUP_ENABLE;
  if (gpio_config(&busy) != ESP_OK) {
    setError("BUSY GPIO setup failed");
    return false;
  }
  gpio_set_level(board::kEpaperCs, 1);

  spi_bus_config_t bus = {};
  bus.miso_io_num = -1;
  bus.mosi_io_num = board::kEpaperMosi;
  bus.sclk_io_num = board::kEpaperSck;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = kChunkBytes;
  esp_err_t result = spi_bus_initialize(kSpiHost, &bus, SPI_DMA_CH_AUTO);
  if (result != ESP_OK && result != ESP_ERR_INVALID_STATE) {
    setError(esp_err_to_name(result));
    return false;
  }

  spi_device_interface_config_t device = {};
  device.clock_speed_hz = 10 * 1000 * 1000;
  device.mode = 0;
  device.spics_io_num = -1;
  device.queue_size = 1;
  device.flags = SPI_DEVICE_HALFDUPLEX;
  spi_device_handle_t handle = nullptr;
  result = spi_bus_add_device(kSpiHost, &device, &handle);
  if (result != ESP_OK) {
    setError(esp_err_to_name(result));
    return false;
  }
  spi_ = handle;

  if (!reset()) return false;

  const uint8_t cmdAa[] = {0x49, 0x55, 0x20, 0x08, 0x09, 0x18};
  const uint8_t cmd03[] = {0x00, 0x54, 0x00, 0x44};
  const uint8_t cmd05[] = {0x40, 0x1F, 0x1F, 0x2C};
  const uint8_t cmd06[] = {0x6F, 0x1F, 0x17, 0x49};
  const uint8_t cmd08[] = {0x6F, 0x1F, 0x1F, 0x22};
  const uint8_t resolution[] = {0x03, 0x20, 0x01, 0xE0};

  auto commandWithData = [this](uint8_t command, const uint8_t* data,
                                size_t length) {
    if (!sendCommand(command)) return false;
    for (size_t i = 0; i < length; ++i) {
      if (!sendData(data[i])) return false;
    }
    return true;
  };

  const uint8_t v01 = 0x3F;
  const uint8_t v00[] = {0x5F, 0x69};
  const uint8_t v30 = 0x03;
  const uint8_t v50 = 0x3F;
  const uint8_t v60[] = {0x02, 0x00};
  const uint8_t v84 = 0x01;
  const uint8_t vE3 = 0x2F;
  if (!commandWithData(0xAA, cmdAa, sizeof(cmdAa)) ||
      !commandWithData(0x01, &v01, 1) ||
      !commandWithData(0x00, v00, sizeof(v00)) ||
      !commandWithData(0x03, cmd03, sizeof(cmd03)) ||
      !commandWithData(0x05, cmd05, sizeof(cmd05)) ||
      !commandWithData(0x06, cmd06, sizeof(cmd06)) ||
      !commandWithData(0x08, cmd08, sizeof(cmd08)) ||
      !commandWithData(0x30, &v30, 1) ||
      !commandWithData(0x50, &v50, 1) ||
      !commandWithData(0x60, v60, sizeof(v60)) ||
      !commandWithData(0x61, resolution, sizeof(resolution)) ||
      !commandWithData(0x84, &v84, 1) ||
      !commandWithData(0xE3, &vE3, 1) || !sendCommand(0x04) ||
      !waitUntilIdle(kBusyTimeoutMs)) {
    return false;
  }

  lastError_ = "";
  initialized_ = true;
  powered_ = true;
  fastLut_ = false;
  Serial.println("[epaper] initialized 800x480");
  return true;
}

bool EpaperDisplay::powerOn() {
  if (powered_) return true;
  if (!sendCommand(0x04) || !waitUntilIdle(kBusyTimeoutMs)) return false;
  powered_ = true;
  return true;
}

bool EpaperDisplay::powerOff() {
  if (!powered_) return true;
  if (!sendCommand(0x02) || !sendData(0x00) ||
      !waitUntilIdle(kBusyTimeoutMs)) {
    return false;
  }
  powered_ = false;
  return true;
}

bool EpaperDisplay::alignPartialWindow(int16_t& x, int16_t& y, int16_t& width,
                                       int16_t& height) {
  if (x < 0) {
    width += x;
    x = 0;
  }
  if (y < 0) {
    height += y;
    y = 0;
  }
  if ((x & 1) != 0) {
    --x;
    ++width;
  }
  if ((width & 1) != 0) ++width;
  if (x >= board::kDisplayWidth || y >= board::kDisplayHeight || width <= 0 ||
      height <= 0) {
    setError("invalid partial window");
    return false;
  }
  if (x + width > board::kDisplayWidth) {
    width = board::kDisplayWidth - x;
  }
  if (y + height > board::kDisplayHeight) {
    height = board::kDisplayHeight - y;
  }
  if ((width & 1) != 0) --width;
  if (width <= 0 || height <= 0) {
    setError("invalid partial window");
    return false;
  }
  return true;
}

bool EpaperDisplay::setPartialWindow(int16_t x, int16_t y, int16_t width,
                                     int16_t height) {
  winX_ = x;
  winY_ = y;
  winW_ = width;
  winH_ = height;
  const uint16_t xe = static_cast<uint16_t>(x + width - 1);
  // GDEP073E01 needs an extra gate line on the Y end coordinate.
  const uint16_t ye = static_cast<uint16_t>(y + height);
  return sendCommand(0x83) && sendData(static_cast<uint8_t>(x / 256)) &&
         sendData(static_cast<uint8_t>(x % 256)) &&
         sendData(static_cast<uint8_t>(xe / 256)) &&
         sendData(static_cast<uint8_t>(xe % 256)) &&
         sendData(static_cast<uint8_t>(y / 256)) &&
         sendData(static_cast<uint8_t>(y % 256)) &&
         sendData(static_cast<uint8_t>(ye / 256)) &&
         sendData(static_cast<uint8_t>(ye % 256)) && sendData(0x01);
}

bool EpaperDisplay::refresh(bool powerOffAfter) {
  if (!waitUntilIdle(kBusyTimeoutMs) || !disarmFastLut()) return false;
  const uint8_t booster[] = {0x6F, 0x1F, 0x17, 0x49};
  powered_ = false;
  if (!sendCommand(0x04) || !waitUntilIdle(kBusyTimeoutMs) ||
      !sendCommand(0x06)) {
    return false;
  }
  powered_ = true;
  for (uint8_t value : booster) {
    if (!sendData(value)) return false;
  }
  if (!sendCommand(0x50) || !sendData(0x3F) || !sendCommand(0x12) ||
      !sendData(0x00) || !waitUntilIdle(kBusyTimeoutMs)) {
    return false;
  }
  if (!powerOffAfter) return true;
  return powerOff();
}

bool EpaperDisplay::armFastLut() {
  if (fastLut_) return true;
  const uint32_t started = millis();
  Serial.println("[epaper] select fast OTP LUT (0xE0/0xE6/0xA5)");
  // PLL FRS=7, then Good Display's 3x OTP load. 0xA5 is async; a timeout
  // still leaves 0x12 available so digits can move.
  const bool ok =
      sendCommand(0x30) && sendData(0x07) && sendCommand(0xE0) &&
      sendData(0x02) && sendCommand(0xE6) && sendData(0x5A) &&
      sendCommand(0xA5) && sendData(0x00) &&
      waitUntilIdle(kFastLutTimeoutMs) && sendCommand(0xA5) &&
      sendData(0x01) && waitUntilIdle(kFastLutTimeoutMs) &&
      sendCommand(0xE6) && sendData(0x00) && waitUntilIdle(kFastLutTimeoutMs);
  fastLut_ = true;
  Serial.printf("[epaper] fast LUT %s in %u ms\n", ok ? "ok" : "timeout",
                static_cast<unsigned>(millis() - started));
  return true;
}

bool EpaperDisplay::disarmFastLut() {
  if (!fastLut_) return true;
  fastLut_ = false;
  return sendCommand(0xE0) && sendData(0x00) && sendCommand(0x30) &&
         sendData(0x03);
}

bool EpaperDisplay::refreshPartial() {
  if (!waitUntilIdle(kBusyTimeoutMs) || !disarmFastLut() || !powerOn()) {
    return false;
  }
  if (winW_ <= 0 || winH_ <= 0) {
    setError("no partial window");
    return false;
  }
  return setPartialWindow(winX_, winY_, winW_, winH_) && sendCommand(0x50) &&
         sendData(0xFF) && sendCommand(0x12) && sendData(0x00) &&
         waitUntilIdle(kBusyTimeoutMs);
}

bool EpaperDisplay::refreshFast() {
  if (!waitUntilIdle(kBusyTimeoutMs) || !powerOn()) return false;
  if (winW_ <= 0 || winH_ <= 0) {
    setError("no partial window");
    return false;
  }
  const uint32_t started = millis();
  armFastLut();
  // 0x12 DRF is the only command that moves particles. The short LUT makes
  // this a pixel push instead of the 12–15s full-color waveform.
  if (!setPartialWindow(winX_, winY_, winW_, winH_) || !sendCommand(0x50) ||
      !sendData(0xFF) || !sendCommand(0x12) || !sendData(0x00) ||
      !waitUntilIdle(kBusyTimeoutMs)) {
    return false;
  }
  Serial.printf("[epaper] 0x12 push %dx%d in %u ms\n", static_cast<int>(winW_),
                static_cast<int>(winH_),
                static_cast<unsigned>(millis() - started));
  lastError_ = "";
  return true;
}

bool EpaperDisplay::display(const uint8_t* framebuffer, size_t length,
                            bool powerOffAfter) {
  if (length != board::kFramebufferBytes) {
    setError("wrong framebuffer size");
    return false;
  }
  if (!waitUntilIdle(kBusyTimeoutMs)) return false;
  return setPartialWindow(0, 0, board::kDisplayWidth, board::kDisplayHeight) &&
         sendCommand(0x10) && sendBuffer(framebuffer, length) &&
         refresh(powerOffAfter);
}

bool EpaperDisplay::writePartial(const uint8_t* framebuffer, int16_t x,
                                 int16_t y, int16_t width, int16_t height) {
  if (!initialized_ || framebuffer == nullptr) {
    setError("not initialized");
    return false;
  }
  if (!alignPartialWindow(x, y, width, height) ||
      !waitUntilIdle(kBusyTimeoutMs) || !powerOn()) {
    return false;
  }
  const uint32_t started = millis();
  const size_t stride = board::kDisplayWidth / 2;
  const size_t rowBytes = static_cast<size_t>(width / 2);
  if (!setPartialWindow(x, y, width, height) || !sendCommand(0x10)) {
    return false;
  }
  gpio_set_level(board::kEpaperDc, 1);
  gpio_set_level(board::kEpaperCs, 0);
  bool ok = true;
  for (int16_t row = 0; ok && row < height; ++row) {
    ok = transmit(framebuffer + (static_cast<size_t>(y + row) * stride) +
                      static_cast<size_t>(x / 2),
                  rowBytes);
  }
  gpio_set_level(board::kEpaperCs, 1);
  if (!ok) return false;
  Serial.printf("[epaper] RAM write %d,%d %dx%d in %u ms (no refresh)\n",
                static_cast<int>(x), static_cast<int>(y),
                static_cast<int>(width), static_cast<int>(height),
                static_cast<unsigned>(millis() - started));
  return true;
}

bool EpaperDisplay::displayPartial(const uint8_t* framebuffer, int16_t x,
                                   int16_t y, int16_t width, int16_t height,
                                   bool refresh, bool fast) {
  if (!writePartial(framebuffer, x, y, width, height)) return false;
  if (!refresh) return true;
  if (fast) return refreshFast();
  const uint32_t started = millis();
  if (!refreshPartial()) return false;
  Serial.printf("[epaper] partial refresh %dx%d in %u ms\n",
                static_cast<int>(winW_), static_cast<int>(winH_),
                static_cast<unsigned>(millis() - started));
  return true;
}

bool EpaperDisplay::clear(EpaperColor color) {
  uint8_t* framebuffer =
      static_cast<uint8_t*>(ps_malloc(board::kFramebufferBytes));
  if (framebuffer == nullptr) {
    setError("clear framebuffer allocation failed");
    return false;
  }
  const uint8_t packed = (static_cast<uint8_t>(color) << 4) |
                         static_cast<uint8_t>(color);
  memset(framebuffer, packed, board::kFramebufferBytes);
  const bool ok = display(framebuffer, board::kFramebufferBytes);
  free(framebuffer);
  return ok;
}

bool EpaperDisplay::sleep() {
  if (!initialized_) {
    parkPinsForSleep();
    return true;
  }
  Serial.println("[epaper] entering controller deep sleep");
  fastLut_ = false;
  const bool ok = waitUntilIdle(kBusyTimeoutMs) && powerOff() &&
                  sendCommand(0x07) && sendData(0xA5);
  if (ok) {
    initialized_ = false;
    parkPinsForSleep();
    Serial.println("[epaper] controller deep sleep confirmed");
  } else {
    setError("controller deep sleep failed");
  }
  return ok;
}
