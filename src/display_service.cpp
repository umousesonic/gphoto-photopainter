#include "display_service.h"

#include <esp_heap_caps.h>

#include "board_config.h"

PackedEpaperCanvas::PackedEpaperCanvas(uint8_t* framebuffer)
    : Adafruit_GFX(board::kDisplayWidth, board::kDisplayHeight),
      framebuffer_(framebuffer) {}

void PackedEpaperCanvas::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (framebuffer_ == nullptr || x < 0 || y < 0 ||
      x >= board::kDisplayWidth || y >= board::kDisplayHeight) {
    return;
  }
  // The panel is mounted opposite its controller's native scan direction.
  x = board::kDisplayWidth - 1 - x;
  y = board::kDisplayHeight - 1 - y;
  const size_t index = static_cast<size_t>(y) * (board::kDisplayWidth / 2) +
                       static_cast<size_t>(x / 2);
  const uint8_t nibble = static_cast<uint8_t>(color) & 0x0F;
  if ((x & 1) == 0) {
    framebuffer_[index] = (framebuffer_[index] & 0x0F) | (nibble << 4);
  } else {
    framebuffer_[index] = (framebuffer_[index] & 0xF0) | nibble;
  }
}

void PackedEpaperCanvas::clear(EpaperColor color) {
  const uint8_t value = static_cast<uint8_t>(color);
  memset(framebuffer_, (value << 4) | value, board::kFramebufferBytes);
}

bool DisplayService::begin() {
  if (!psramFound()) {
    Serial.println("[display] PSRAM is not available");
    return false;
  }
  framebuffer_ = static_cast<uint8_t*>(
      heap_caps_malloc(board::kFramebufferBytes,
                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (framebuffer_ == nullptr) {
    Serial.printf("[display] failed to allocate %u bytes in PSRAM\n",
                  static_cast<unsigned>(board::kFramebufferBytes));
    return false;
  }
  canvas_ = new PackedEpaperCanvas(framebuffer_);
  if (canvas_ == nullptr) {
    Serial.println("[display] canvas allocation failed");
    return false;
  }
  canvas_->clear(EpaperColor::kWhite);
  Serial.printf("[display] PSRAM %u free, framebuffer %u bytes\n",
                static_cast<unsigned>(ESP.getFreePsram()),
                static_cast<unsigned>(board::kFramebufferBytes));
  return display_.begin();
}

void DisplayService::drawHeader(const char* title) {
  canvas_->setTextWrap(false);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setTextSize(4);
  canvas_->setCursor(30, 28);
  canvas_->print(title);
  canvas_->drawFastHLine(30, 72, board::kDisplayWidth - 60,
                         static_cast<uint16_t>(EpaperColor::kRed));
}

void DisplayService::drawWrapped(const String& text, int16_t y, uint8_t size) {
  canvas_->setTextSize(size);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  const int charsPerLine = (board::kDisplayWidth - 60) / (6 * size);
  int start = 0;
  while (start < text.length() && y < board::kDisplayHeight - 20) {
    int end = min(start + charsPerLine, static_cast<int>(text.length()));
    if (end < text.length()) {
      const int space = text.lastIndexOf(' ', end);
      if (space > start) end = space;
    }
    canvas_->setCursor(30, y);
    canvas_->print(text.substring(start, end));
    start = end;
    while (start < text.length() && text[start] == ' ') ++start;
    y += 8 * size + 10;
  }
}

bool DisplayService::showFramebuffer() {
  return framebuffer_ != nullptr &&
         display_.display(framebuffer_, board::kFramebufferBytes);
}

bool DisplayService::sleepPanel() {
  return display_.sleep();
}

bool DisplayService::showStage1() {
  canvas_->clear(EpaperColor::kWhite);
  drawHeader("PHOTOPAINTER");
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlue));
  canvas_->setTextSize(5);
  canvas_->setCursor(80, 130);
  canvas_->print("STAGE 1: DISPLAY OK");
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setTextSize(3);
  canvas_->setCursor(80, 230);
  canvas_->print("800 x 480 SIX-COLOR E-PAPER");
  canvas_->setCursor(80, 285);
  canvas_->printf("PSRAM FREE: %u KB", ESP.getFreePsram() / 1024);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kGreen));
  canvas_->setCursor(80, 355);
  canvas_->print("PANEL INITIALIZATION PASSED");
  return showFramebuffer();
}

bool DisplayService::showWakeTest(WakeReason reason, uint32_t count,
                                  const char* scheduler) {
  canvas_->clear((count & 1U) ? EpaperColor::kWhite : EpaperColor::kYellow);
  drawHeader("STAGE 2: DEEP-SLEEP WAKE");
  canvas_->setTextSize(4);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setCursor(50, 130);
  canvas_->printf("WAKE #%u", static_cast<unsigned>(count));
  canvas_->setCursor(50, 205);
  canvas_->printf("SOURCE: %s", wakeReasonName(reason));
  canvas_->setCursor(50, 280);
  canvas_->printf("NEXT: %s / 5 SEC", scheduler);
  canvas_->setTextSize(2);
  canvas_->setCursor(50, 380);
  canvas_->print("BOOT=CONFIG TEST   KEY=REGULAR WAKE TEST");
  return showFramebuffer();
}

bool DisplayService::showMessage(const char* title, const String& line1,
                                 const String& line2, const String& line3) {
  canvas_->clear(EpaperColor::kWhite);
  drawHeader(title);
  drawWrapped(line1, 115, 3);
  drawWrapped(line2, 245, 2);
  drawWrapped(line3, 350, 2);
  return showFramebuffer();
}
