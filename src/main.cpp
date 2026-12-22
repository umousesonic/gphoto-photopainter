#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_wifi.h>
#include <time.h>

#include "app_types.h"
#include "board_config.h"
#include "config_portal.h"
#include "config_store.h"
#include "display_service.h"
#include "esp_power.h"
#include "google_album.h"
#include "image_renderer.h"
#include "network_probe.h"
#include "network_state.h"
#include "partial_probe.h"
#include "power_service.h"
#include "rtc_service.h"
#include "tls_trust.h"
#include "wake_manager.h"

namespace {
RTC_DATA_ATTR uint32_t gWakeCount = 0;
RTC_DATA_ATTR uint8_t gPeriodicArmed = 0;
volatile bool gPortalRequested = false;
volatile bool gNextPhotoRequested = false;
volatile bool gStatusBarRequested = false;
constexpr uint32_t kClearHoldMs = 5000;
constexpr uint32_t kButtonDebounceMs = 150;

DisplayService gDisplay;
ConfigStore gConfigStore;
GoogleAlbum gAlbum;
ImageRenderer gRenderer;
RtcService gRtc(Wire);
WakeManager gWake;
PowerService gPower(Wire);

void clearStoredConfiguration() {
  gConfigStore.clear();
  tlsTrustClear();
  setNetworkReconnectEnabled(false);
  WiFi.disconnect(true, true);
  Serial.println(
      "[config] app settings, downloaded CA roots, and saved Wi-Fi erased");
}

void buttonMonitorTask(void*) {
  WakeManager::claimDigitalPins();
  uint32_t bootPressedAt = 0;
  uint32_t keyPressedAt = 0;
  while (true) {
    if (WakeManager::pinLow(board::kBootButton)) {
      if (bootPressedAt == 0) bootPressedAt = millis();
    } else {
      const uint32_t heldMs =
          bootPressedAt == 0 ? 0 : millis() - bootPressedAt;
      if (heldMs >= kClearHoldMs) {
        Serial.println("[button] BOOT long press requested configuration erase");
        clearStoredConfiguration();
        gPortalRequested = true;
      } else if (heldMs >= kButtonDebounceMs) {
        Serial.println("[button] BOOT requested status bar");
        gStatusBarRequested = true;
      }
      bootPressedAt = 0;
    }

    if (WakeManager::pinLow(board::kKeyButton)) {
      if (keyPressedAt == 0) keyPressedAt = millis();
    } else {
      const uint32_t heldMs =
          keyPressedAt == 0 ? 0 : millis() - keyPressedAt;
      if (heldMs >= kButtonDebounceMs) {
        Serial.println("[button] KEY requested random photo");
        gNextPhotoRequested = true;
      }
      keyPressedAt = 0;
    }
    delay(20);
  }
}

bool consumePortalRequest() {
  if (!gPortalRequested) return false;
  gPortalRequested = false;
  return true;
}

bool consumeNextPhotoRequest() {
  if (!gNextPhotoRequested) return false;
  gNextPhotoRequested = false;
  return true;
}

bool consumeStatusBarRequest() {
  if (!gStatusBarRequested) return false;
  gStatusBarRequested = false;
  return true;
}

void rememberSsid() {
  const String ssid = WiFi.SSID();
  if (ssid.length() > 0) gConfigStore.setLastSsid(ssid);
}

StatusBarInfo currentStatusBar() {
  StatusBarInfo info;
  struct tm now = {};
  if (gRtc.readDateTime(now)) {
    char clock[8] = {};
    snprintf(clock, sizeof(clock), "%02d:%02d", now.tm_hour, now.tm_min);
    info.timeText = clock;
  }

  String ssid = WiFi.SSID();
  if (ssid.isEmpty()) ssid = gConfigStore.lastSsid();
  if (ssid.isEmpty()) ssid = "Wi-Fi";
  info.wifiText =
      ssid + (WiFi.status() == WL_CONNECTED ? "  ON" : "  OFF");

  uint32_t count = gAlbum.photoCount();
  if (count == 0) count = gConfigStore.photoCount();
  const int32_t index = gConfigStore.lastPhotoIndex();
  if (index >= 0 && count > 0) {
    info.photoText = String(index + 1) + "/" + count;
  }

  info.batteryPercent = gPower.batteryPercent();
  info.charging = gPower.batteryCharging();
  return info;
}

bool overlayStatusBar() {
  gStatusBarRequested = false;
  if (!gDisplay.showStatusBar(currentStatusBar())) {
    Serial.printf("[app] status bar failed: %s\n", gDisplay.lastError());
    return false;
  }
  Serial.println("[app] status bar shown");
  return true;
}

void overlayStatusBarIfRequested() {
  if (consumeStatusBarRequest()) overlayStatusBar();
}

[[noreturn]] void haltAwake(const char* reason) {
  Serial.printf("[app] refusing deep sleep: %s\n", reason);
  Serial.flush();
  while (true) delay(1000);
}

void stopNetwork() {
  setNetworkReconnectEnabled(false);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  const esp_err_t stopped = esp_wifi_stop();
  Serial.printf("[wifi] stop: %s\n", esp_err_to_name(stopped));
  delay(100);
}

void sleepDisplay() {
  if (!gDisplay.sleepPanel()) {
    Serial.printf("[app] panel sleep warning: %s\n", gDisplay.lastError());
    return;
  }
  gPower.panelRail(false);
}

[[noreturn]] void sleepButtonsOnly() {
  stopNetwork();
  sleepDisplay();
  gRtc.disableAlarm();
  gPeriodicArmed = 0;
  if (!gWake.armButtonsOnly()) {
    haltAwake("Boot/Key wake could not be armed");
  }
  gWake.enterDeepSleep();
}

[[noreturn]] void sleepPeriodic(uint32_t seconds) {
  stopNetwork();
  sleepDisplay();
  if (!gWake.armPeriodic(seconds, gRtc)) {
    Serial.println("[app] no periodic scheduler armed; falling back to buttons");
    gPeriodicArmed = 0;
    if (!gWake.armButtonsOnly()) {
      haltAwake("no wake source could be armed");
    }
  } else {
    gPeriodicArmed = 1;
  }
  gWake.enterDeepSleep();
}

[[noreturn]] void sleepAfterStatus() {
  if (gPeriodicArmed && gRtc.alarmEnabled()) {
    stopNetwork();
    sleepDisplay();
    if (!gWake.armButtonsWithRtc() && !gWake.armButtonsOnly()) {
      haltAwake("status-bar sleep could not be armed");
    }
    gWake.enterDeepSleep();
  }
  if (gPeriodicArmed) {
    const AppConfig config = gConfigStore.load();
    if (config.configured) sleepPeriodic(config.refreshSeconds);
  }
  sleepButtonsOnly();
}

void syncRtcFromNetwork() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[app] NTP skipped: Wi-Fi is not connected");
    return;
  }
  configTime(0, 0, "time.google.com", "pool.ntp.org");
  const uint32_t started = millis();
  time_t now = time(nullptr);
  while (now < 1700000000 && millis() - started < 20000) {
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("[app] Wi-Fi dropped during NTP; reconnecting");
      WiFi.reconnect();
    }
    delay(250);
    now = time(nullptr);
  }
  if (now >= 1700000000) {
    if (gRtc.setFromUnixTime(now)) Serial.println("[app] RTC synchronized by NTP");
    tlsTrustRefresh();
  } else {
    Serial.println("[app] NTP synchronization timed out");
  }
}

[[noreturn]] void showErrorAndSleep(const char* title, const String& detail,
                                    uint32_t retrySeconds,
                                    bool periodic = true) {
  gDisplay.showMessage(title, detail,
                       periodic ? "A bounded retry has been scheduled."
                                : "Press BOOT to configure again.");
  if (periodic) sleepPeriodic(retrySeconds);
  sleepButtonsOnly();
}

bool prepareConfiguredNetwork(WakeReason reason, bool forceConfiguration,
                              AppConfig& config) {
  (void)reason;
  ConfigPortal portal(gDisplay, gConfigStore);
  bool forcePortal = forceConfiguration;
  while (true) {
    overlayStatusBarIfRequested();
    if (forcePortal || !config.configured) {
      consumePortalRequest();
      config = gConfigStore.load();
      const PortalResult result = portal.run(config);
      if (result != PortalResult::kSaved) {
        sleepButtonsOnly();
      }
      config = gConfigStore.load();
      if (!config.configured) {
        showErrorAndSleep("CONFIGURATION FAILED",
                          "Saved values did not pass validation.", 0, false);
      }
      rememberSsid();
      forcePortal = false;
    }

    if (portal.connectStored(45000)) {
      rememberSsid();
      return true;
    }
    if (consumePortalRequest()) {
      forcePortal = true;
      continue;
    }
    overlayStatusBarIfRequested();
    showErrorAndSleep(
        "WI-FI UNAVAILABLE",
        "Could not connect to the saved 2.4 GHz Wi-Fi.",
        15 * 60);
  }
}

[[noreturn]] void runPhotoWorkflow(WakeReason reason,
                                   bool forceConfiguration) {
  AppConfig config = gConfigStore.load();
  bool forcePortal = forceConfiguration;
  while (true) {
    overlayStatusBarIfRequested();
    const bool buttonRequest = consumePortalRequest();
    prepareConfiguredNetwork(reason, forcePortal || buttonRequest, config);
    forcePortal = false;
    syncRtcFromNetwork();
    overlayStatusBarIfRequested();
    if (consumePortalRequest()) {
      forcePortal = true;
      continue;
    }

    Serial.println("[app] navigating configured Google Photos album");
    overlayStatusBarIfRequested();
    if (consumePortalRequest()) {
      forcePortal = true;
      continue;
    }
    if (!gAlbum.load(config.albumUrl)) {
      overlayStatusBarIfRequested();
      if (consumePortalRequest()) {
        forcePortal = true;
        continue;
      }
      showErrorAndSleep("ALBUM RETRIEVAL FAILED", gAlbum.lastError(), 15 * 60);
    }
    gConfigStore.setPhotoCount(gAlbum.photoCount());

    int32_t selected = -1;
    const String photoUrl = gAlbum.randomPhotoUrl(
        gConfigStore.lastPhotoIndex(), &selected);
    if (photoUrl.isEmpty()) {
      showErrorAndSleep("EMPTY ALBUM", "No usable photo URL was found.",
                        15 * 60);
    }
    Serial.printf("[app] random photo %d/%u\n",
                  static_cast<int>(selected) + 1,
                  static_cast<unsigned>(gAlbum.photoCount()));
    overlayStatusBarIfRequested();
    DownloadedImage image;
    if (!gAlbum.downloadJpeg(photoUrl, image)) {
      overlayStatusBarIfRequested();
      if (consumePortalRequest()) {
        forcePortal = true;
        continue;
      }
      showErrorAndSleep("PHOTO DOWNLOAD FAILED", gAlbum.lastError(), 15 * 60);
    }
    if (consumePortalRequest()) {
      image.release();
      forcePortal = true;
      continue;
    }
    overlayStatusBarIfRequested();

#if APP_STAGE == 3
    gDisplay.showMessage(
        "STAGE 3: RETRIEVAL OK",
        "Public shared-album HTML parsed successfully.",
        String("Photos found: ") + gAlbum.photoCount(),
        String("Photo ") + (selected + 1) + "/" + gAlbum.photoCount() +
            ", JPEG " + image.length + " bytes");
    image.release();
    gConfigStore.setLastPhotoIndex(selected);
    gConfigStore.setPhotoCount(gAlbum.photoCount());
    overlayStatusBarIfRequested();
    if (consumeNextPhotoRequest()) {
      reason = WakeReason::kKeyButton;
      continue;
    }
    sleepButtonsOnly();
#else
    gRenderer.setAdjustments(config.brightness, config.contrast,
                             config.saturation);
    if (!gRenderer.decode(image, gDisplay.framebuffer())) {
      const String error = gRenderer.lastError();
      image.release();
      showErrorAndSleep("JPEG DECODE FAILED", error, 15 * 60);
    }
    image.release();
    if (!gDisplay.showFramebuffer()) {
      showErrorAndSleep("E-PAPER UPDATE FAILED", gDisplay.lastError(),
                        15 * 60);
    }
    gConfigStore.setLastPhotoIndex(selected);
    gConfigStore.setPhotoCount(gAlbum.photoCount());
    overlayStatusBarIfRequested();
    if (consumeNextPhotoRequest()) {
      reason = WakeReason::kKeyButton;
      continue;
    }

#if APP_STAGE == 4
    Serial.println(
        "[app] Stage 4 complete; periodic refresh intentionally off");
    sleepButtonsOnly();
#else
    sleepPeriodic(config.refreshSeconds);
#endif
#endif
  }
}
}  // namespace

#ifndef PIO_UNIT_TESTING
void setup() {
  Serial.begin(115200);
  delay(500);
  prepareEspPower();
  beginNetworkStateTracking();
  Serial.printf("\nPhotoPainter stage %d\n", APP_STAGE);
  Serial.printf("Flash %u MB, PSRAM %u MB\n",
                static_cast<unsigned>(ESP.getFlashChipSize() / 1024 / 1024),
                static_cast<unsigned>(ESP.getPsramSize() / 1024 / 1024));

  Wire.begin(board::kI2cSda, board::kI2cScl);
  Wire.setClock(400000);
  gPower.begin();
  gRtc.begin();
  const WakeReason reason = gWake.classify();
#if APP_STAGE >= 3
  if (reason == WakeReason::kKeyButton) {
    while (WakeManager::pinLow(board::kKeyButton)) delay(20);
    delay(50);
    gNextPhotoRequested = false;
  }
  if (reason != WakeReason::kBootButton) {
    xTaskCreate(buttonMonitorTask, "buttons", 2048, nullptr, 2, nullptr);
  }
#endif
  if (reason == WakeReason::kPcf85063 || gRtc.alarmActive()) {
    gRtc.clearAlarm();
  }
  Serial.printf("[app] wake reason: %s\n", wakeReasonName(reason));

  if (!gDisplay.begin()) {
    Serial.printf("[app] display initialization failed: %s\n",
                  gDisplay.lastError());
#if APP_NETWORK_TEST
    Serial.println("[nettest] continuing without the panel");
#elif APP_PARTIAL_TEST
    Serial.println("[partial-demo] panel required; stopping");
    return;
#elif APP_COUNTER_TEST
    Serial.println("[counter-demo] panel required; stopping");
    return;
#elif APP_STAGE >= 2
    sleepPeriodic(15 * 60);
    return;
#else
    return;
#endif
  }

#if APP_NETWORK_TEST
  runNetworkProbe(gDisplay);
#elif APP_PARTIAL_TEST
  runPartialRefreshDemo(gDisplay);
#elif APP_COUNTER_TEST
  runCounterDemo(gDisplay);
#elif APP_STAGE == 1
  if (!gDisplay.showStage1()) {
    Serial.printf("[app] Stage 1 panel update failed: %s\n",
                  gDisplay.lastError());
  } else {
    Serial.println("[app] Stage 1 completed");
  }
#elif APP_STAGE == 2
  ++gWakeCount;
  if (gRtc.available() && !gRtc.clockValid()) gRtc.setFromBuildTime();
  gDisplay.showWakeTest(reason, gWakeCount, gWake.schedulerName());
  if (!gWake.armPeriodic(30, gRtc)) {
    gDisplay.showMessage("STAGE 2 FAILED",
                         "No wake scheduler could be armed.",
                         "Check PCF85063, GPIO6, and build flags.");
    if (!gWake.armButtonsOnly()) haltAwake("Stage 2 wake setup failed");
  }
  gWake.enterDeepSleep();
#else
  if (reason == WakeReason::kBootButton) {
    overlayStatusBar();
    if (WakeManager::pinLow(board::kBootButton)) {
      const uint32_t pressedAt = millis();
      while (WakeManager::pinLow(board::kBootButton) &&
             millis() - pressedAt < kClearHoldMs) {
        delay(20);
      }
      if (millis() - pressedAt >= kClearHoldMs) {
        Serial.println(
            "[button] BOOT held 5 seconds after status bar; erasing configuration");
        clearStoredConfiguration();
        while (WakeManager::pinLow(board::kBootButton)) delay(20);
        delay(50);
        gPortalRequested = false;
        gStatusBarRequested = false;
        xTaskCreate(buttonMonitorTask, "buttons", 2048, nullptr, 2, nullptr);
        runPhotoWorkflow(reason, true);
      }
    }
    while (WakeManager::pinLow(board::kBootButton)) delay(20);
    delay(50);
    gPortalRequested = false;
    gStatusBarRequested = false;
    xTaskCreate(buttonMonitorTask, "buttons", 2048, nullptr, 2, nullptr);
    sleepAfterStatus();
  }
  runPhotoWorkflow(reason, false);
#endif
}

void loop() {
  delay(1000);
}
#endif
