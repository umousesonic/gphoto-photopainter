#include "network_state.h"

#include <WiFi.h>

void beginNetworkStateTracking() {}

bool networkReady() {
  return WiFi.status() == WL_CONNECTED &&
         static_cast<uint32_t>(WiFi.localIP()) != 0;
}

void setNetworkReconnectEnabled(bool) {}
