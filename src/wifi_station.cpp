#include "wifi_station.h"

#include <WiFi.h>
#include <cstring>
#include <esp_wifi.h>
#include <ping/ping_sock.h>

#include "config_store.h"

namespace {
constexpr uint32_t kFastConnectTimeoutMs = 8000;
constexpr uint32_t kConnectPollMs = 200;

bool waitForStation(uint32_t started, uint32_t timeoutMs) {
  while (WiFi.status() != WL_CONNECTED) {
    const uint32_t elapsed = millis() - started;
    if (elapsed >= timeoutMs) return false;
    const uint32_t remaining = timeoutMs - elapsed;
    delay(remaining < kConnectPollMs ? remaining : kConnectPollMs);
  }
  return true;
}

const char* authName(wifi_auth_mode_t mode) {
  switch (mode) {
    case WIFI_AUTH_OPEN:
      return "OPEN";
    case WIFI_AUTH_WEP:
      return "WEP";
    case WIFI_AUTH_WPA_PSK:
      return "WPA";
    case WIFI_AUTH_WPA2_PSK:
      return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:
      return "WPA/WPA2";
    case WIFI_AUTH_WPA3_PSK:
      return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:
      return "WPA2/WPA3";
    default:
      return "OTHER";
  }
}

struct PingWait {
  volatile bool done = false;
  uint32_t received = 0;
  uint32_t sent = 0;
};

void onPingEnd(esp_ping_handle_t handle, void* args) {
  auto* wait = static_cast<PingWait*>(args);
  esp_ping_get_profile(handle, ESP_PING_PROF_REQUEST, &wait->sent,
                       sizeof(wait->sent));
  esp_ping_get_profile(handle, ESP_PING_PROF_REPLY, &wait->received,
                       sizeof(wait->received));
  wait->done = true;
}
}  // namespace

void configureStationRadio() {
  WiFi.mode(WIFI_STA);
  WiFi.enableIPv6(false);
  WiFi.setSleep(WIFI_PS_NONE);
  WiFi.setAutoReconnect(true);
  WiFi.setMinSecurity(WIFI_AUTH_WPA2_PSK);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

  const uint8_t protocol =
      WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N;
  Serial.printf("[wifi] protocol 11b/g/n: %s\n",
                esp_err_to_name(esp_wifi_set_protocol(WIFI_IF_STA, protocol)));
  Serial.printf("[wifi] bandwidth HT20: %s\n",
                esp_err_to_name(esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20)));
  Serial.printf("[wifi] power save none: %s\n",
                esp_err_to_name(esp_wifi_set_ps(WIFI_PS_NONE)));
  Serial.printf("[wifi] inactive time 15s: %s\n",
                esp_err_to_name(esp_wifi_set_inactive_time(WIFI_IF_STA, 15)));
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
}

bool connectSavedStation(uint32_t timeoutMs) {
  const uint32_t started = millis();
  configureStationRadio();
  if (WiFi.status() == WL_CONNECTED) return true;

  // WiFi.SSID() returns the associated AP's SSID, not the saved SSID.
  wifi_config_t saved = {};
  const esp_err_t read = esp_wifi_get_config(WIFI_IF_STA, &saved);
  if (read != ESP_OK) {
    Serial.printf("[wifi] could not read saved station config: %s\n",
                  esp_err_to_name(read));
    return false;
  }
  if (saved.sta.ssid[0] == '\0') {
    Serial.println("[wifi] no saved SSID");
    return false;
  }
  // The SDK fields may fill their entire buffers without a terminator.
  char ssid[sizeof(saved.sta.ssid) + 1] = {};
  char password[sizeof(saved.sta.password) + 1] = {};
  memcpy(ssid, saved.sta.ssid, sizeof(saved.sta.ssid));
  memcpy(password, saved.sta.password, sizeof(saved.sta.password));

  uint8_t savedChannel = 0;
  uint8_t savedBSSID[6] = {};
  ConfigStore store;
  const bool hasHint = store.loadStationHint(savedChannel, savedBSSID);
  if (hasHint) {
    Serial.printf(
        "[wifi] fast connect ch %u BSSID %02X:%02X:%02X:%02X:%02X:%02X\n",
        savedChannel, savedBSSID[0], savedBSSID[1], savedBSSID[2], savedBSSID[3],
        savedBSSID[4], savedBSSID[5]);
  } else {
    Serial.println("[wifi] fast connect without a stored AP");
  }

  WiFi.disconnect(false, false);
  WiFi.setScanMethod(WIFI_FAST_SCAN);
  WiFi.begin(ssid, password, hasHint ? savedChannel : 0,
             hasHint ? savedBSSID : nullptr, true);
  const uint32_t fastBudget =
      timeoutMs < kFastConnectTimeoutMs ? timeoutMs : kFastConnectTimeoutMs;
  if (waitForStation(started, fastBudget)) return true;

  WiFi.disconnect(false, false);
  if (millis() - started < timeoutMs) {
    Serial.println("[wifi] fast connect missed; scanning all channels");
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.begin(ssid, password, 0, nullptr, true);
    if (waitForStation(started, timeoutMs)) return true;
    WiFi.disconnect(false, false);
  }
  return false;
}

void rememberConnectedAp() {
  wifi_ap_record_t ap = {};
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK || ap.primary == 0) return;
  ConfigStore store;
  store.saveStationHint(ap.primary, ap.bssid);
  Serial.printf("[wifi] stored fast-connect ch %u\n", ap.primary);
}

void applyPublicDns() {
  const bool ok =
      WiFi.setDNS(IPAddress(8, 8, 8, 8), IPAddress(1, 1, 1, 1));
  Serial.printf("[wifi] set DNS 8.8.8.8 / 1.1.1.1: %s\n", ok ? "ok" : "fail");
}

void prepareStationAfterConnect() {
  WiFi.softAPdisconnect(true);
  applyPublicDns();
  logStationLink();
  rememberConnectedAp();
  configureStationRadio();
  delay(300);
}

void logStationLink() {
  Serial.printf(
      "[wifi] IP %s gw %s mask %s DNS %s %s RSSI %d dBm ch %d status %d\n",
      WiFi.localIP().toString().c_str(), WiFi.gatewayIP().toString().c_str(),
      WiFi.subnetMask().toString().c_str(), WiFi.dnsIP(0).toString().c_str(),
      WiFi.dnsIP(1).toString().c_str(), WiFi.RSSI(), WiFi.channel(),
      WiFi.status());

  wifi_ap_record_t ap = {};
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return;
  const char* phy = ap.phy_11ax  ? "11ax"
                    : ap.phy_11n ? "11n"
                    : ap.phy_11g ? "11g"
                                 : "11b";
  Serial.printf(
      "[wifi] BSSID %02X:%02X:%02X:%02X:%02X:%02X auth %s phy %s pairwise %d\n",
      ap.bssid[0], ap.bssid[1], ap.bssid[2], ap.bssid[3], ap.bssid[4],
      ap.bssid[5], authName(ap.authmode), phy, ap.pairwise_cipher);
}

bool tcpReachable(IPAddress ip, uint16_t port, uint32_t timeoutMs) {
  WiFiClient client;
  const uint32_t started = millis();
  const bool ok = client.connect(ip, port, static_cast<int32_t>(timeoutMs));
  Serial.printf("[wifi] TCP %s:%u %s (%u ms)\n", ip.toString().c_str(), port,
                ok ? "OK" : "FAIL",
                static_cast<unsigned>(millis() - started));
  client.stop();
  return ok;
}

bool icmpPing(IPAddress ip, uint32_t count) {
  ip_addr_t target = {};
  target.type = IPADDR_TYPE_V4;
  target.u_addr.ip4.addr = static_cast<uint32_t>(ip);

  PingWait wait;
  esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
  config.count = count;
  config.interval_ms = 200;
  config.timeout_ms = 800;
  config.target_addr = target;

  esp_ping_callbacks_t callbacks = {};
  callbacks.cb_args = &wait;
  callbacks.on_ping_end = onPingEnd;

  esp_ping_handle_t ping = nullptr;
  if (esp_ping_new_session(&config, &callbacks, &ping) != ESP_OK) {
    Serial.printf("[wifi] ping %s session failed\n", ip.toString().c_str());
    return false;
  }
  esp_ping_start(ping);
  const uint32_t deadline = millis() + count * 1200 + 500;
  while (!wait.done && static_cast<int32_t>(millis() - deadline) < 0) {
    delay(20);
  }
  esp_ping_stop(ping);
  esp_ping_delete_session(ping);
  Serial.printf("[wifi] ping %s %u/%u replies\n", ip.toString().c_str(),
                wait.received, wait.sent);
  return wait.received > 0;
}
