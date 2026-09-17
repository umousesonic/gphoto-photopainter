#pragma once

#include <Arduino.h>

void beginNetworkStateTracking();
bool networkReady();
void setNetworkReconnectEnabled(bool enabled);
