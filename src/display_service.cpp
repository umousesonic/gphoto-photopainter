#include "display_service.h"

#include <esp_heap_caps.h>

#include "board_config.h"

namespace {
constexpr int16_t kUiX = 16;
constexpr int16_t kUiY = 16;
constexpr int16_t kUiW = 768;
constexpr int16_t kUiH = 232;
constexpr int16_t kCountX = 200;
constexpr int16_t kCountY = 180;
constexpr int16_t kCountW = 400;
constexpr int16_t kCountH = 140;
constexpr uint8_t kMaxPartialUpdates = 6;

void userToNative(int16_t x, int16_t y, int16_t w, int16_t h, int16_t& nx,
                  int16_t& ny) {
  nx = board::kDisplayWidth - x - w;
  ny = board::kDisplayHeight - y - h;
}
}  // namespace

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

void DisplayService::drawWrapped(const String& text, int16_t y, uint8_t size,
                                 int16_t maxY) {
  canvas_->setTextSize(size);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  const int charsPerLine = (board::kDisplayWidth - 60) / (6 * size);
  if (maxY < 0) maxY = board::kDisplayHeight - 20;
  int start = 0;
  while (start < text.length() && y < maxY) {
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

bool DisplayService::showFramebuffer(bool powerOff) {
  if (framebuffer_ == nullptr) return false;
  partialUpdates_ = 0;
  return display_.display(framebuffer_, board::kFramebufferBytes, powerOff);
}

bool DisplayService::sleepPanel() {
  partialUpdates_ = 0;
  return display_.sleep();
}

void DisplayService::drawUiMessage(const char* title, const String& line1,
                                   const String& line2, const String& line3) {
  canvas_->fillRect(kUiX, kUiY, kUiW, kUiH,
                    static_cast<uint16_t>(EpaperColor::kWhite));
  canvas_->drawRect(kUiX, kUiY, kUiW, kUiH,
                    static_cast<uint16_t>(EpaperColor::kRed));
  canvas_->setTextWrap(false);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setTextSize(3);
  canvas_->setCursor(kUiX + 16, kUiY + 12);
  canvas_->print(title);
  canvas_->drawFastHLine(kUiX + 16, kUiY + 42, kUiW - 32,
                         static_cast<uint16_t>(EpaperColor::kRed));
  const int16_t maxY = kUiY + kUiH - 8;
  drawWrapped(line1, kUiY + 56, 2, maxY);
  drawWrapped(line2, kUiY + 108, 2, maxY);
  drawWrapped(line3, kUiY + 160, 2, maxY);
}

bool DisplayService::showUiOverlay() {
  int16_t nx = 0;
  int16_t ny = 0;
  userToNative(kUiX, kUiY, kUiW, kUiH, nx, ny);
  if (partialUpdates_ < kMaxPartialUpdates &&
      display_.displayPartial(framebuffer_, nx, ny, kUiW, kUiH, true, true)) {
    ++partialUpdates_;
    return true;
  }
  Serial.println("[display] UI overlay falling back to full refresh");
  canvas_->clear(EpaperColor::kWhite);
  return false;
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

bool DisplayService::showPartialDemoBackground() {
  static const EpaperColor kBands[] = {
      EpaperColor::kBlack,  EpaperColor::kWhite, EpaperColor::kYellow,
      EpaperColor::kRed,    EpaperColor::kBlue,  EpaperColor::kGreen};
  const int16_t bandW = board::kDisplayWidth / 6;
  for (int i = 0; i < 6; ++i) {
    canvas_->fillRect(static_cast<int16_t>(i * bandW), 0, bandW,
                      board::kDisplayHeight,
                      static_cast<uint16_t>(kBands[i]));
  }
  canvas_->fillRect(20, 300, 760, 140,
                    static_cast<uint16_t>(EpaperColor::kWhite));
  canvas_->setTextWrap(false);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setTextSize(3);
  canvas_->setCursor(40, 320);
  canvas_->print("FULL REFRESH BANDS");
  canvas_->setTextSize(2);
  canvas_->setCursor(40, 370);
  canvas_->print("These colors must remain after overlays.");
  canvas_->setCursor(40, 400);
  canvas_->print("If they flash, partial window failed.");
  return showFramebuffer();
}

void DisplayService::drawCounterDigits(uint32_t count) {
  canvas_->fillRect(kCountX, kCountY, kCountW, kCountH,
                    static_cast<uint16_t>(EpaperColor::kWhite));
  canvas_->drawRect(kCountX, kCountY, kCountW, kCountH,
                    static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setTextWrap(false);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setTextSize(12);
  canvas_->setCursor(kCountX + 28, kCountY + 28);
  canvas_->printf("%04u", static_cast<unsigned>(count % 10000U));
}

bool DisplayService::showCounterBackground() {
  canvas_->clear(EpaperColor::kWhite);
  canvas_->setTextWrap(false);
  canvas_->setTextColor(static_cast<uint16_t>(EpaperColor::kBlack));
  canvas_->setTextSize(3);
  canvas_->setCursor(40, 40);
  canvas_->print("NO-REFRESH COUNTER");
  canvas_->setTextSize(2);
  canvas_->setCursor(40, 90);
  canvas_->print("White screen, then 0x10 SRAM + 0x12 pixel push.");
  canvas_->setCursor(40, 360);
  canvas_->print("0x12 DRF is the push; RAM-only 0x10 is invisible.");
  canvas_->setCursor(40, 400);
  canvas_->print("KEY=step  BOOT=full-color waveform of the number");
  drawCounterDigits(0);
  return showFramebuffer(false);
}

bool DisplayService::writeCounter(uint32_t count) {
  drawCounterDigits(count);
  int16_t nx = 0;
  int16_t ny = 0;
  userToNative(kCountX, kCountY, kCountW, kCountH, nx, ny);
  return display_.displayPartial(framebuffer_, nx, ny, kCountW, kCountH, true,
                                 true);
}

bool DisplayService::refreshLastPartial() {
  return display_.refreshPartial();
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
  drawUiMessage(title, line1, line2, line3);
  if (showUiOverlay()) return true;
  drawUiMessage(title, line1, line2, line3);
  return showFramebuffer();
}
