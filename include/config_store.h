#pragma once

#include <Preferences.h>

#include "app_types.h"

class ConfigStore {
 public:
  AppConfig load();
  bool save(const AppConfig& config);
  int32_t lastPhotoIndex();
  void setLastPhotoIndex(int32_t index);
  uint32_t photoCount();
  void setPhotoCount(uint32_t count);
  String lastSsid();
  void setLastSsid(const String& ssid);
  void clear();
  static bool isValidAlbumUrl(const String& value);
  static bool isValidAdjustment(uint8_t value);

 private:
  Preferences preferences_;
};
