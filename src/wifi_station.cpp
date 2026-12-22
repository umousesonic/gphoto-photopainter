#include "wifi_station.h"

#include <WiFi.h>
#include <cstring>
#include <esp_wifi.h>
#include <ping/ping_sock.h>

#include "config_store.h"

namespace {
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

void configureStationRadio(bool fastScan) {
  WiFi.mode(WIFI_STA);
  WiFi.enableIPv6(false);
  WiFi.setSleep(WIFI_PS_NONE);
  WiFi.setAutoReconnect(true);
  WiFi.setMinSecurity(WIFI_AUTH_WPA2_PSK);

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

  wifi_config_t config = {};
  if (esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK) return;

  config.sta.pmf_cfg.capable = true;
  config.sta.pmf_cfg.required = false;
  config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
  config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  if (fastScan) {
    config.sta.scan_method = WIFI_FAST_SCAN;
    uint8_t channel = 0;
    uint8_t bssid[6] = {};
    ConfigStore store;
    if (store.loadStationHint(channel, bssid)) {
      config.sta.channel = channel;
      memcpy(config.sta.bssid, bssid, sizeof(bssid));
      config.sta.bssid_set = true;
      Serial.printf(
          "[wifi] fast connect ch %u BSSID %02X:%02X:%02X:%02X:%02X:%02X\n",
          channel, bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
    } else {
      config.sta.channel = 0;
      config.sta.bssid_set = false;
      Serial.println("[wifi] fast connect without a stored AP");
    }
  } else {
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.channel = 0;
    config.sta.bssid_set = false;
    Serial.println("[wifi] all-channel scan");
  }
  Serial.printf("[wifi] scan config: %s\n",
                esp_err_to_name(esp_wifi_set_config(WIFI_IF_STA, &config)));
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
  configureStationRadio(true);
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
