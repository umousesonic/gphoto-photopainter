#include "network_probe.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>

#include "board_config.h"
#include "tls_trust.h"
#include "wake_manager.h"
#include "wifi_station.h"

namespace {
constexpr char kHttpUrl[] = "http://example.com";
constexpr char kHttpsUrl[] = "https://www.google.com";
constexpr char kAccessPointPassword[] = "paintphotos";
constexpr uint32_t kHttpTimeoutMs = 20000;
constexpr uint32_t kConnectTimeoutSeconds = 20;
constexpr uint32_t kPortalTimeoutSeconds = 5U * 60U;
constexpr uint32_t kRepeatMs = 20000;

String accessPointName() {
  const uint64_t chip = ESP.getEfuseMac();
  char name[24] = {};
  snprintf(name, sizeof(name), "PhotoPainter-%04X",
           static_cast<unsigned>(chip & 0xFFFF));
  return String(name);
}

bool bootHeld(uint32_t holdMs) {
  if (!WakeManager::pinLow(board::kBootButton)) return false;
  const uint32_t started = millis();
  while (WakeManager::pinLow(board::kBootButton)) {
    if (millis() - started >= holdMs) return true;
    delay(20);
  }
  return false;
}

bool resolveHost(const char* host) {
  IPAddress address;
  const uint32_t started = millis();
  const int result = WiFi.hostByName(host, address);
  const bool ok = result == 1 && static_cast<uint32_t>(address) != 0;
  Serial.printf("[nettest] DNS %s -> %s (%d ms, hostByName=%d)\n", host,
                ok ? address.toString().c_str() : "FAIL",
                static_cast<int>(millis() - started), result);
  return ok;
}

String snippetFrom(HTTPClient& http, int maxChars) {
  WiFiClient* stream = http.getStreamPtr();
  if (stream == nullptr) return "";
  String body;
  body.reserve(maxChars);
  const uint32_t started = millis();
  while (static_cast<int>(body.length()) < maxChars &&
         millis() - started < 3000) {
    if (!stream->available()) {
      delay(10);
      continue;
    }
    const int c = stream->read();
    if (c < 0) break;
    body += (c == '\r' || c == '\n') ? ' ' : static_cast<char>(c);
  }
  return body;
}

void showProbe(DisplayService& display, const char* title, const String& line1,
               const String& line2, const String& line3) {
  if (display.framebuffer() == nullptr) return;
  display.showMessage(title, line1, line2, line3);
}

bool httpGet(const char* url) {
  Serial.printf("[nettest] HTTP GET %s\n", url);
  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(url)) {
    Serial.println("[nettest] HTTP begin failed");
    return false;
  }
  const uint32_t started = millis();
  const int code = http.GET();
  Serial.printf("[nettest] HTTP status %d (%s) in %u ms, %d bytes\n", code,
                http.errorToString(code).c_str(),
                static_cast<unsigned>(millis() - started), http.getSize());
  if (code > 0) {
    Serial.printf("[nettest] HTTP body: %s\n", snippetFrom(http, 120).c_str());
  }
  http.end();
  return code >= 200 && code < 400;
}

bool httpsGet(const char* url, bool insecure) {
  Serial.printf("[nettest] HTTPS GET %s (%s)\n", url,
                insecure ? "insecure" : "GTS roots");
  WiFiClientSecure client;
  if (insecure) {
    client.setInsecure();
  } else {
    client.setCACert(tlsTrustPem());
  }
  HTTPClient https;
  https.setTimeout(kHttpTimeoutMs);
  https.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!https.begin(client, url)) {
    Serial.println("[nettest] HTTPS begin failed");
    return false;
  }
  const uint32_t started = millis();
  const int code = https.GET();
  Serial.printf("[nettest] HTTPS status %d (%s) in %u ms, %d bytes\n", code,
                https.errorToString(code).c_str(),
                static_cast<unsigned>(millis() - started), https.getSize());
  if (code > 0) {
    Serial.printf("[nettest] HTTPS body: %s\n",
                  snippetFrom(https, 120).c_str());
  }
  https.end();
  return code >= 200 && code < 400;
}

bool connectWifi(DisplayService& display, bool forcePortal) {
  if (!forcePortal && connectSavedStation(kConnectTimeoutSeconds * 1000U)) {
    prepareStationAfterConnect();
    return true;
  }

  configureStationRadio();
  WiFi.setScanMethod(WIFI_FAST_SCAN);
  WiFiManager manager;
  manager.setConfigPortalTimeout(kPortalTimeoutSeconds);
  manager.setConnectTimeout(kConnectTimeoutSeconds);
  const String apName = accessPointName();
  if (forcePortal) {
    Serial.println("[nettest] resetting saved Wi-Fi and opening portal");
    manager.resetSettings();
  }

  showProbe(
      display, "NETWORK TEST", "Connect your phone to Wi-Fi: " + apName,
      "Password: " + String(kAccessPointPassword) +
          "   Then browse to http://192.168.4.1",
      "HTTP example.com, then HTTPS google.com. BOOT 5s erases Wi-Fi.");
  Serial.printf("[nettest] setup AP %s\n", apName.c_str());
  const bool connected =
      manager.startConfigPortal(apName.c_str(), kAccessPointPassword);
  if (!connected) {
    Serial.println("[nettest] Wi-Fi connect failed");
    showProbe(display, "NETWORK TEST", "Wi-Fi connect failed.",
              "Press BOOT to open the portal again.",
              "Hold BOOT 5 seconds to erase saved credentials.");
    return false;
  }
  prepareStationAfterConnect();
  return true;
}
}  // namespace

void runNetworkProbe(DisplayService& display) {
  pinMode(board::kBootButton, INPUT_PULLUP);
  Serial.println("[nettest] Wi-Fi / HTTP / HTTPS probe");
  Serial.println("[nettest] Hold BOOT 5 seconds at any time to erase Wi-Fi");

  bool forcePortal = bootHeld(150);
  uint32_t lastRun = 0;
  String lastSummary;
  while (true) {
    if (bootHeld(5000)) forcePortal = true;
    if (forcePortal || WiFi.status() != WL_CONNECTED || lastRun == 0 ||
        millis() - lastRun >= kRepeatMs) {
      if (!connectWifi(display, forcePortal)) {
        forcePortal = false;
        delay(1000);
        continue;
      }
      forcePortal = false;

      Serial.println("[nettest] --- round start ---");
      logStationLink();
      const bool gwPing = icmpPing(WiFi.gatewayIP());
      const bool wanPing = icmpPing(IPAddress(8, 8, 8, 8));
      const bool dnsTcp = tcpReachable(IPAddress(8, 8, 8, 8), 53, 2000);
      if (!gwPing) {
        Serial.println(
            "[nettest] no ICMP to the gateway. Association is up but unicast "
            "is not. Typical causes: Wi-Fi 6/WPA3 mixed mode, mesh/band "
            "steering, guest/AP isolation, or high DTIM. Try a phone "
            "hotspot: 2.4 GHz, WPA2-only, not a guest network.");
      }

      bool dnsHttp = false;
      bool dnsHttps = false;
      bool httpOk = false;
      bool httpsOk = false;
      if (gwPing || wanPing || dnsTcp) {
        dnsHttp = resolveHost("example.com");
        dnsHttps = resolveHost("www.google.com");
        resolveHost("lh3.googleusercontent.com");
        resolveHost("photos.app.goo.gl");
        httpOk = httpGet(kHttpUrl);
        httpsOk = httpsGet(kHttpsUrl, false);
        if (!httpsOk) {
          Serial.println("[nettest] HTTPS with CA failed; retrying insecure");
          httpsOk = httpsGet(kHttpsUrl, true);
        }
      } else {
        Serial.println("[nettest] skipping DNS/HTTP until LAN ping works");
        WiFi.reconnect();
      }

      char summary[120];
      snprintf(summary, sizeof(summary),
               "ping gw %s wan %s  DNS %s  HTTP %s  HTTPS %s",
               gwPing ? "OK" : "FAIL", wanPing ? "OK" : "FAIL",
               dnsHttp && dnsHttps ? "OK" : "FAIL", httpOk ? "OK" : "FAIL",
               httpsOk ? "OK" : "FAIL");
      Serial.printf("[nettest] %s\n", summary);
      if (lastSummary != summary) {
        showProbe(display, "NETWORK TEST",
                  String("Wi-Fi ") + WiFi.SSID() + "  " +
                      WiFi.localIP().toString(),
                  summary,
                  "Repeats every 20s on serial. BOOT 5s erases Wi-Fi.");
        lastSummary = summary;
      }
      lastRun = millis();
    }
    delay(50);
  }
}
