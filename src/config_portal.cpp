#include "config_portal.h"

#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_wifi.h>

#include "wifi_station.h"

namespace {
constexpr char kAccessPointPassword[] = "paintphotos";
constexpr uint32_t kPortalTimeoutSeconds = 5U * 60U;
}  // namespace

String ConfigPortal::accessPointName() const {
  const uint64_t chip = ESP.getEfuseMac();
  char name[24] = {};
  snprintf(name, sizeof(name), "PhotoPainter-%04X",
           static_cast<unsigned>(chip & 0xFFFF));
  return String(name);
}

bool ConfigPortal::connectStored(uint32_t timeoutMs) {
  WiFi.softAPdisconnect(true);
  const uint32_t started = millis();
  const uint32_t deadline = started + timeoutMs;
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect(false, false);
    configureStationRadio(true);
    Serial.printf("[wifi] fast connect start: %s\n",
                  esp_err_to_name(esp_wifi_connect()));
    const uint32_t fastBudget = timeoutMs < 8000 ? timeoutMs : 8000;
    while (WiFi.status() != WL_CONNECTED &&
           millis() - started < fastBudget) {
      delay(200);
    }
    if (WiFi.status() != WL_CONNECTED &&
        static_cast<int32_t>(millis() - deadline) < 0) {
      Serial.println("[wifi] fast connect missed; scanning all channels");
      WiFi.disconnect(false, false);
      configureStationRadio(false);
      Serial.printf("[wifi] all-channel start: %s\n",
                    esp_err_to_name(esp_wifi_connect()));
      while (WiFi.status() != WL_CONNECTED &&
             static_cast<int32_t>(millis() - deadline) < 0) {
        delay(200);
      }
    }
  } else {
    configureStationRadio(true);
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Failed to connect");
    return false;
  }

  prepareStationAfterConnect();
  Serial.println("connected...yeey :)");
  return true;
}

PortalResult ConfigPortal::run(const AppConfig& current) {
  char album[513] = {};
  char interval[16] = {};
  char brightness[8] = {};
  char contrast[8] = {};
  char saturation[8] = {};
  current.albumUrl.substring(0, sizeof(album) - 1).toCharArray(
      album, sizeof(album));
  snprintf(interval, sizeof(interval), "%u",
           static_cast<unsigned>(current.refreshSeconds));
  snprintf(brightness, sizeof(brightness), "%u", current.brightness);
  snprintf(contrast, sizeof(contrast), "%u", current.contrast);
  snprintf(saturation, sizeof(saturation), "%u", current.saturation);

  WiFi.mode(WIFI_STA);
  configureStationRadio();
  WiFiManager manager;
  WiFiManagerParameter albumParameter(
      "album", "Public Google Photos shared-album URL", album, sizeof(album));
  WiFiManagerParameter intervalParameter(
      "interval", "Refresh interval in seconds (minimum 60)", interval,
      sizeof(interval));
  WiFiManagerParameter brightnessParameter(
      "bright", "Brightness (0-200, 100=normal; after LUT)", brightness,
      sizeof(brightness));
  WiFiManagerParameter contrastParameter(
      "contrast", "Contrast (0-200, 100=normal; after LUT)", contrast,
      sizeof(contrast));
  WiFiManagerParameter saturationParameter(
      "sat", "Saturation (0-200, 100=normal; after LUT)", saturation,
      sizeof(saturation));
  manager.addParameter(&albumParameter);
  manager.addParameter(&intervalParameter);
  manager.addParameter(&brightnessParameter);
  manager.addParameter(&contrastParameter);
  manager.addParameter(&saturationParameter);
  manager.setConfigPortalTimeout(kPortalTimeoutSeconds);
  manager.setConnectTimeout(20);

  const String apName = accessPointName();
  display_.showMessage(
      "CONFIGURATION REQUIRED",
      "Connect your phone to Wi-Fi: " + apName,
      "Password: " + String(kAccessPointPassword) +
          "   Then browse to http://192.168.4.1",
      "Portal closes after 5 minutes. BOOT opens it again.");

  Serial.printf("[portal] AP %s, timeout %u sec\n", apName.c_str(),
                static_cast<unsigned>(kPortalTimeoutSeconds));
  const bool connected =
      manager.startConfigPortal(apName.c_str(), kAccessPointPassword);
  if (!connected) {
    manager.stopConfigPortal();
    WiFi.mode(WIFI_OFF);
    Serial.println("[portal] timed out");
    return PortalResult::kTimedOut;
  }

  prepareStationAfterConnect();

  auto parseAdjustment = [](const char* text, uint8_t& value) {
    if (text == nullptr || *text == '\0') return false;
    char* end = nullptr;
    const unsigned long parsed = strtoul(text, &end, 10);
    if (end == text || *end != '\0' || parsed > kAdjustmentMaximum) {
      return false;
    }
    value = static_cast<uint8_t>(parsed);
    return true;
  };

  AppConfig next;
  next.albumUrl = albumParameter.getValue();
  next.albumUrl.trim();
  char* end = nullptr;
  const unsigned long parsedInterval =
      strtoul(intervalParameter.getValue(), &end, 10);
  next.refreshSeconds = static_cast<uint32_t>(parsedInterval);
  if (end == intervalParameter.getValue() || *end != '\0' ||
      !parseAdjustment(brightnessParameter.getValue(), next.brightness) ||
      !parseAdjustment(contrastParameter.getValue(), next.contrast) ||
      !parseAdjustment(saturationParameter.getValue(), next.saturation) ||
      !store_.save(next)) {
    display_.showMessage("INVALID CONFIGURATION",
                         "Use a public Google Photos share link or direct lh3 image URL.",
                         "Refresh 60-2332800 sec. Brightness/contrast/saturation 0-200.",
                         "Press BOOT to try configuration again.");
    WiFi.mode(WIFI_OFF);
    return PortalResult::kInvalid;
  }

  Serial.println("[portal] configuration saved");
  return PortalResult::kSaved;
}
