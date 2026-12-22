#pragma once

// Call once at boot, before Wi-Fi starts.
void prepareEspPower();
// Deep-sleep domain policy. Call immediately before esp_deep_sleep_start().
void configureDeepSleepPower();
void releaseUnusedPinHolds();
void parkUnusedPins();
