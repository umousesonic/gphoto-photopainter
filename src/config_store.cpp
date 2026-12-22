#include "config_store.h"

namespace {
constexpr char kNamespace[] = "photopainter";
constexpr uint32_t kMinimumRefreshSeconds = 60;
// A PCF85063 alarm has no month field. Keeping intervals below the shortest
// month prevents a day-of-month match before the intended target.
constexpr uint32_t kMaximumRefreshSeconds = 27U * 24U * 60U * 60U;

uint8_t loadAdjustment(Preferences& preferences, const char* key) {
  const uint8_t value = preferences.getUChar(key, kAdjustmentNeutral);
  return ConfigStore::isValidAdjustment(value) ? value : kAdjustmentNeutral;
}
}  // namespace

bool ConfigStore::isValidAlbumUrl(const String& value) {
  return value.startsWith("https://photos.app.goo.gl/") ||
         value.startsWith("https://photos.google.com/share/") ||
         value.startsWith("https://lh3.googleusercontent.com/");
}

bool ConfigStore::isValidAdjustment(uint8_t value) {
  return value <= kAdjustmentMaximum;
}

AppConfig ConfigStore::load() {
  AppConfig config;
  if (!preferences_.begin(kNamespace, true)) return config;
  config.albumUrl = preferences_.getString("album", "");
  config.refreshSeconds =
      preferences_.getUInt("refresh", 6U * 60U * 60U);
  config.brightness = loadAdjustment(preferences_, "bright");
  config.contrast = loadAdjustment(preferences_, "contrast");
  config.saturation = loadAdjustment(preferences_, "sat");
  const bool saved = preferences_.getBool("configured", false);
  preferences_.end();
  config.configured =
      saved && isValidAlbumUrl(config.albumUrl) &&
      config.refreshSeconds >= kMinimumRefreshSeconds &&
      config.refreshSeconds <= kMaximumRefreshSeconds;
  return config;
}

bool ConfigStore::save(const AppConfig& config) {
  if (!isValidAlbumUrl(config.albumUrl) ||
      config.refreshSeconds < kMinimumRefreshSeconds ||
      config.refreshSeconds > kMaximumRefreshSeconds ||
      !isValidAdjustment(config.brightness) ||
      !isValidAdjustment(config.contrast) ||
      !isValidAdjustment(config.saturation)) {
    return false;
  }
  if (!preferences_.begin(kNamespace, false)) return false;
  const bool ok =
      preferences_.putString("album", config.albumUrl) > 0 &&
      preferences_.putUInt("refresh", config.refreshSeconds) ==
          sizeof(uint32_t) &&
      preferences_.putUChar("bright", config.brightness) == sizeof(uint8_t) &&
      preferences_.putUChar("contrast", config.contrast) == sizeof(uint8_t) &&
      preferences_.putUChar("sat", config.saturation) == sizeof(uint8_t) &&
      preferences_.putBool("configured", true) == sizeof(bool);
  preferences_.end();
  return ok;
}

int32_t ConfigStore::lastPhotoIndex() {
  if (!preferences_.begin(kNamespace, true)) return -1;
  const int32_t index = preferences_.getInt("lastphoto", -1);
  preferences_.end();
  return index;
}

void ConfigStore::setLastPhotoIndex(int32_t index) {
  if (!preferences_.begin(kNamespace, false)) return;
  preferences_.putInt("lastphoto", index);
  preferences_.end();
}

uint32_t ConfigStore::photoCount() {
  if (!preferences_.begin(kNamespace, true)) return 0;
  const uint32_t count = preferences_.getUInt("photocnt", 0);
  preferences_.end();
  return count;
}

void ConfigStore::setPhotoCount(uint32_t count) {
  if (!preferences_.begin(kNamespace, false)) return;
  preferences_.putUInt("photocnt", count);
  preferences_.end();
}

String ConfigStore::lastSsid() {
  if (!preferences_.begin(kNamespace, true)) return "";
  const String value = preferences_.getString("ssid", "");
  preferences_.end();
  return value;
}

void ConfigStore::setLastSsid(const String& ssid) {
  if (!preferences_.begin(kNamespace, false)) return;
  preferences_.putString("ssid", ssid);
  preferences_.end();
}

bool ConfigStore::loadStationHint(uint8_t& channel, uint8_t bssid[6]) {
  if (!preferences_.begin(kNamespace, true)) return false;
  channel = preferences_.getUChar("apch", 0);
  const size_t length = preferences_.getBytes("apbssid", bssid, 6);
  preferences_.end();
  return channel >= 1 && channel <= 14 && length == 6;
}

void ConfigStore::saveStationHint(uint8_t channel, const uint8_t bssid[6]) {
  if (channel < 1 || channel > 14 || bssid == nullptr) return;
  if (!preferences_.begin(kNamespace, false)) return;
  preferences_.putUChar("apch", channel);
  preferences_.putBytes("apbssid", bssid, 6);
  preferences_.end();
}

void ConfigStore::clear() {
  if (!preferences_.begin(kNamespace, false)) return;
  preferences_.clear();
  preferences_.end();
}
