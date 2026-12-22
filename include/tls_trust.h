#pragma once

// PEM passed to WiFiClientSecure::setCACert. Built-in GTS roots, plus any
// newer self-signed GTS roots saved from https://pki.goog/roots.pem.
const char* tlsTrustPem();

// Best-effort refresh after Wi-Fi and NTP. Keeps the current roots on failure.
void tlsTrustRefresh();

// Drops roots downloaded from pki.goog. Built-in roots stay in the firmware.
void tlsTrustClear();
