#include "partial_probe.h"

#include "board_config.h"
#include "wake_manager.h"

namespace {
constexpr uint32_t kButtonDebounceMs = 150;
constexpr uint8_t kAutoOverlays = 3;

void waitRelease(gpio_num_t pin) {
  while (WakeManager::pinLow(pin)) delay(20);
  delay(50);
}

bool waitButtons(gpio_num_t& pressed) {
  while (true) {
    if (WakeManager::pinLow(board::kKeyButton)) {
      const uint32_t started = millis();
      waitRelease(board::kKeyButton);
      if (millis() - started >= kButtonDebounceMs) {
        pressed = board::kKeyButton;
        return true;
      }
    }
    if (WakeManager::pinLow(board::kBootButton)) {
      const uint32_t started = millis();
      waitRelease(board::kBootButton);
      if (millis() - started >= kButtonDebounceMs) {
        pressed = board::kBootButton;
        return true;
      }
    }
    delay(20);
  }
}

bool fullBackground(DisplayService& display, uint32_t& elapsedMs) {
  const uint32_t started = millis();
  const bool ok = display.showPartialDemoBackground();
  elapsedMs = millis() - started;
  Serial.printf("[partial-demo] full refresh %s in %u ms\n",
                ok ? "ok" : display.lastError(),
                static_cast<unsigned>(elapsedMs));
  return ok;
}

bool overlay(DisplayService& display, uint8_t index, uint32_t& elapsedMs) {
  const uint32_t started = millis();
  const bool ok = display.showMessage(
      "PARTIAL UPDATE",
      String("Overlay ") + index +
          ". Color bands below this box must not flash or clear.",
      "KEY = another overlay. BOOT = new full-refresh background.",
      String("If this is much faster than the full refresh, 0x83 works."));
  elapsedMs = millis() - started;
  Serial.printf("[partial-demo] overlay %u %s in %u ms\n",
                static_cast<unsigned>(index),
                ok ? "ok" : display.lastError(),
                static_cast<unsigned>(elapsedMs));
  return ok;
}
}  // namespace

void runPartialRefreshDemo(DisplayService& display) {
  Serial.println("[partial-demo] full color-band refresh, then UI overlays");
  WakeManager::claimDigitalPins();

  uint32_t fullMs = 0;
  if (!fullBackground(display, fullMs)) return;

  uint8_t overlayIndex = 0;
  uint32_t firstOverlayMs = 0;
  for (uint8_t i = 0; i < kAutoOverlays; ++i) {
    uint32_t overlayMs = 0;
    if (!overlay(display, ++overlayIndex, overlayMs)) return;
    if (i == 0) firstOverlayMs = overlayMs;
  }

  Serial.printf(
      "[partial-demo] compare full %u ms vs first overlay %u ms\n",
      static_cast<unsigned>(fullMs), static_cast<unsigned>(firstOverlayMs));
  Serial.println(
      "[partial-demo] KEY=another overlay  BOOT=restore color bands");

  while (true) {
    gpio_num_t pressed = GPIO_NUM_NC;
    waitButtons(pressed);
    if (pressed == board::kBootButton) {
      overlayIndex = 0;
      if (!fullBackground(display, fullMs)) return;
      uint32_t overlayMs = 0;
      if (!overlay(display, ++overlayIndex, overlayMs)) return;
      continue;
    }
    uint32_t overlayMs = 0;
    if (!overlay(display, ++overlayIndex, overlayMs)) return;
  }
}

void runCounterDemo(DisplayService& display) {
  Serial.println("[counter-demo] white full refresh, then 0x12 pixel push");
  WakeManager::claimDigitalPins();

  const uint32_t whiteStarted = millis();
  if (!display.showCounterBackground()) {
    Serial.printf("[counter-demo] white refresh failed: %s\n",
                  display.lastError());
    return;
  }
  Serial.printf("[counter-demo] white refresh in %u ms; panel stays powered\n",
                static_cast<unsigned>(millis() - whiteStarted));
  Serial.println("[counter-demo] auto-counts: 0x10 SRAM then 0x12 DRF (fast LUT)");
  Serial.println("[counter-demo] KEY=step  BOOT=full-color waveform of the number");

  uint32_t count = 0;
  uint32_t lastStep = millis();
  while (true) {
    bool step = false;
    bool waveform = false;
    if (WakeManager::pinLow(board::kKeyButton)) {
      const uint32_t held = millis();
      waitRelease(board::kKeyButton);
      if (millis() - held >= kButtonDebounceMs) step = true;
    }
    if (WakeManager::pinLow(board::kBootButton)) {
      const uint32_t held = millis();
      waitRelease(board::kBootButton);
      if (millis() - held >= kButtonDebounceMs) waveform = true;
    }
    if (!step && (millis() - lastStep >= 1000)) step = true;

    if (step) {
      ++count;
      lastStep = millis();
      const uint32_t started = millis();
      const bool ok = display.writeCounter(count);
      Serial.printf("[counter-demo] %04u %s in %u ms (0x12 push)\n",
                    static_cast<unsigned>(count % 10000U),
                    ok ? "ok" : display.lastError(),
                    static_cast<unsigned>(millis() - started));
      if (!ok) return;
    }
    if (waveform) {
      const uint32_t started = millis();
      const bool ok = display.refreshLastPartial();
      Serial.printf("[counter-demo] waveform %s in %u ms\n",
                    ok ? "ok" : display.lastError(),
                    static_cast<unsigned>(millis() - started));
      if (!ok) return;
    }
    delay(20);
  }
}
