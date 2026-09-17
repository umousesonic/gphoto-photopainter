#pragma once

#include <Preferences.h>

#include "app_types.h"

class ConfigStore {
 public:
  AppConfig load();
  bool save(const AppConfig& config);
  int32_t lastPhotoIndex();
  void setLastPhotoIndex(int32_t index);
  void clear();
  static bool isValidAlbumUrl(const String& value);
  static bool isValidAdjustment(uint8_t value);

 private:
  Preferences preferences_;
};
