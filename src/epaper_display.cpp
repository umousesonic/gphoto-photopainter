#include "epaper_display.h"

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_err.h>

namespace {
constexpr spi_host_device_t kSpiHost = SPI3_HOST;
constexpr uint32_t kBusyTimeoutMs = 45000;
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

bool EpaperDisplay::begin() {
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
  Serial.println("[epaper] initialized 800x480");
  return true;
}

bool EpaperDisplay::refresh() {
  const uint8_t booster[] = {0x6F, 0x1F, 0x17, 0x49};
  if (!sendCommand(0x04) || !waitUntilIdle(kBusyTimeoutMs) ||
      !sendCommand(0x06)) {
    return false;
  }
  for (uint8_t value : booster) {
    if (!sendData(value)) return false;
  }
  return sendCommand(0x12) && sendData(0x00) &&
         waitUntilIdle(kBusyTimeoutMs) && sendCommand(0x02) &&
         sendData(0x00) && waitUntilIdle(kBusyTimeoutMs);
}

bool EpaperDisplay::display(const uint8_t* framebuffer, size_t length) {
  if (length != board::kFramebufferBytes) {
    setError("wrong framebuffer size");
    return false;
  }
  return sendCommand(0x10) && sendBuffer(framebuffer, length) && refresh();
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
  if (!initialized_) return true;
  Serial.println("[epaper] entering controller deep sleep");
  const bool ok = sendCommand(0x02) && sendData(0x00) &&
                  waitUntilIdle(kBusyTimeoutMs) && sendCommand(0x07) &&
                  sendData(0xA5);
  if (ok) {
    initialized_ = false;
    Serial.println("[epaper] controller deep sleep confirmed");
  } else {
    setError("controller deep sleep failed");
  }
  return ok;
}
