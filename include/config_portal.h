#pragma once

#include <Arduino.h>

#include "app_types.h"
#include "config_store.h"
#include "display_service.h"

enum class PortalResult : uint8_t {
  kSaved,
  kTimedOut,
  kInvalid,
};

class ConfigPortal {
 public:
  ConfigPortal(DisplayService& display, ConfigStore& store)
      : display_(display), store_(store) {}

  bool connectStored(uint32_t timeoutMs = 20000);
  PortalResult run(const AppConfig& current);
  String accessPointName() const;

 private:
  DisplayService& display_;
  ConfigStore& store_;
};
