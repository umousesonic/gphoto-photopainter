#include "tls_trust.h"

#include <cstring>
#include <ctime>

#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <mbedtls/x509_crt.h>

#include "google_root_ca.h"

namespace {
constexpr char kNamespace[] = "tlstrust";
constexpr char kExtraKey[] = "extra";
constexpr char kNextKey[] = "next";
constexpr char kRootsUrl[] = "https://pki.goog/roots.pem";
constexpr uint32_t kSuccessIntervalSeconds = 7U * 24U * 60U * 60U;
constexpr uint32_t kRetryIntervalSeconds = 6U * 60U * 60U;
constexpr time_t kMinimumUnixTime = 1700000000;
constexpr size_t kExtraMax = 6000;
constexpr size_t kDownloadMax = 48U * 1024U;

char* gCombined = nullptr;
bool gCacheReady = false;

void* allocBuf(size_t bytes) {
  void* pointer =
      heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (pointer == nullptr) pointer = malloc(bytes);
  return pointer;
}

void dropCache() {
  free(gCombined);
  gCombined = nullptr;
  gCacheReady = false;
}

const char* findBytes(const char* hay, size_t hayLen, const char* needle) {
  const size_t needleLen = strlen(needle);
  if (needleLen == 0 || hayLen < needleLen) return nullptr;
  const char* end = hay + hayLen - needleLen + 1;
  for (const char* cursor = hay; cursor < end; ++cursor) {
    if (memcmp(cursor, needle, needleLen) == 0) return cursor;
  }
  return nullptr;
}

bool lineContains(const char* window, size_t windowLen, const char* prefix,
                  const char* token) {
  const char* line = findBytes(window, windowLen, prefix);
  if (line == nullptr) return false;
  const char* windowEnd = window + windowLen;
  const char* lineEnd = line;
  while (lineEnd < windowEnd && *lineEnd != '\n') ++lineEnd;
  return findBytes(line, static_cast<size_t>(lineEnd - line), token) !=
         nullptr;
}

size_t countCerts(const char* pem) {
  size_t count = 0;
  if (pem == nullptr) return 0;
  for (const char* cursor = pem;
       (cursor = strstr(cursor, "-----BEGIN CERTIFICATE-----")) != nullptr;
       cursor += 10) {
    ++count;
  }
  return count;
}

bool pemParses(const char* pem) {
  if (pem == nullptr || pem[0] == '\0') return false;
  mbedtls_x509_crt chain;
  mbedtls_x509_crt_init(&chain);
  const int parsed = mbedtls_x509_crt_parse(
      &chain, reinterpret_cast<const unsigned char*>(pem), strlen(pem) + 1);
  const bool ok = parsed == 0 && chain.version != 0;
  mbedtls_x509_crt_free(&chain);
  return ok;
}

bool alreadyTrusted(const char* cert, size_t certLen, const char* existing) {
  if (existing == nullptr) return false;
  const char* line = findBytes(cert, certLen, "-----BEGIN CERTIFICATE-----");
  if (line == nullptr) return false;
  const char* end = cert + certLen;
  while (line < end && *line != '\n') ++line;
  if (line >= end) return false;
  ++line;
  const char* lineEnd = line;
  while (lineEnd < end && *lineEnd != '\n' && *lineEnd != '\r') ++lineEnd;
  if (static_cast<size_t>(lineEnd - line) < 16) return false;
  char sample[80];
  size_t sampleLen = static_cast<size_t>(lineEnd - line);
  if (sampleLen >= sizeof(sample)) sampleLen = sizeof(sample) - 1;
  memcpy(sample, line, sampleLen);
  sample[sampleLen] = '\0';
  return strstr(existing, sample) != nullptr;
}

// Copies self-signed "GTS Root …" certificates that are not already built in.
// Returns false when the download is incomplete or the new roots do not fit.
bool extractNewGtsRoots(const char* body, size_t bodyLen, char** extraOut,
                        size_t* gtsRoots) {
  *extraOut = nullptr;
  *gtsRoots = 0;
  char* dest = static_cast<char*>(allocBuf(kExtraMax));
  if (dest == nullptr) return false;
  size_t used = 0;
  dest[0] = '\0';

  const char* window = body;
  const char* cursor = body;
  const char* end = body + bodyLen;
  bool overflow = false;
  while (cursor < end) {
    const char* begin =
        findBytes(cursor, static_cast<size_t>(end - cursor),
                  "-----BEGIN CERTIFICATE-----");
    if (begin == nullptr) break;
    const char* finish =
        findBytes(begin, static_cast<size_t>(end - begin),
                  "-----END CERTIFICATE-----");
    if (finish == nullptr) break;
    finish += strlen("-----END CERTIFICATE-----");
    const size_t windowLen = static_cast<size_t>(begin - window);
    const bool selfSignedGts =
        lineContains(window, windowLen, "# Subject:", "GTS Root") &&
        lineContains(window, windowLen, "# Issuer:", "GTS Root");
    if (selfSignedGts) {
      ++(*gtsRoots);
      const size_t certLen = static_cast<size_t>(finish - begin);
      if (!alreadyTrusted(begin, certLen, kGoogleRootCa) &&
          !alreadyTrusted(begin, certLen, dest)) {
        if (used + certLen + 2 >= kExtraMax) {
          overflow = true;
          break;
        }
        memcpy(dest + used, begin, certLen);
        used += certLen;
        dest[used++] = '\n';
        dest[used] = '\0';
      }
    }
    window = finish;
    cursor = finish;
  }

  if (overflow || *gtsRoots < 4) {
    free(dest);
    return false;
  }
  if (used == 0) {
    free(dest);
    return true;
  }
  *extraOut = dest;
  return true;
}

char* loadStoredExtra() {
  Preferences preferences;
  if (!preferences.begin(kNamespace, true)) return nullptr;
  const size_t length = preferences.getBytesLength(kExtraKey);
  if (length < 64 || length > kExtraMax) {
    preferences.end();
    return nullptr;
  }
  char* extra = static_cast<char*>(allocBuf(length + 1));
  if (extra == nullptr) {
    preferences.end();
    return nullptr;
  }
  const size_t got = preferences.getBytes(kExtraKey, extra, length);
  preferences.end();
  if (got == 0 || got > length) {
    free(extra);
    return nullptr;
  }
  extra[got] = '\0';
  if (!pemParses(extra)) {
    Serial.println("[tls] ignoring stored roots that did not parse");
    free(extra);
    return nullptr;
  }
  return extra;
}

void ensureCache() {
  if (gCacheReady) return;
  gCacheReady = true;
  char* extra = loadStoredExtra();
  if (extra == nullptr) {
    Serial.printf("[tls] trust store: %u built-in GTS root(s)\n",
                  static_cast<unsigned>(countCerts(kGoogleRootCa)));
    return;
  }

  const size_t need = strlen(extra) + strlen(kGoogleRootCa) + 2;
  char* combined = static_cast<char*>(allocBuf(need));
  if (combined == nullptr) {
    Serial.println("[tls] no memory for downloaded roots; using built-in");
    free(extra);
    return;
  }
  snprintf(combined, need, "%s\n%s", extra, kGoogleRootCa);
  if (!pemParses(combined)) {
    Serial.println("[tls] downloaded roots rejected; using built-in");
    free(combined);
    free(extra);
    return;
  }
  gCombined = combined;
  Serial.printf("[tls] trust store: %u built-in + %u downloaded GTS root(s)\n",
                static_cast<unsigned>(countCerts(kGoogleRootCa)),
                static_cast<unsigned>(countCerts(extra)));
  free(extra);
}

bool refreshDue(uint32_t* nowOut) {
  const time_t now = time(nullptr);
  if (now < kMinimumUnixTime) {
    Serial.println("[tls] root refresh skipped until NTP sets the clock");
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) return false;
  *nowOut = static_cast<uint32_t>(now);
  Preferences preferences;
  if (!preferences.begin(kNamespace, true)) return true;
  const uint32_t next = preferences.getUInt(kNextKey, 0);
  preferences.end();
  return *nowOut >= next;
}

void postpone(uint32_t nextUnix) {
  Preferences preferences;
  if (!preferences.begin(kNamespace, false)) return;
  preferences.putUInt(kNextKey, nextUnix);
  preferences.end();
}

bool schedule(uint32_t nextUnix, const char* extra) {
  Preferences preferences;
  if (!preferences.begin(kNamespace, false)) return false;
  bool ok = true;
  if (extra == nullptr || extra[0] == '\0') {
    preferences.remove(kExtraKey);
  } else {
    const size_t bytes = strlen(extra) + 1;
    ok = preferences.putBytes(kExtraKey, extra, bytes) == bytes;
  }
  if (ok) {
    ok = preferences.putUInt(kNextKey, nextUnix) == sizeof(uint32_t);
  }
  preferences.end();
  return ok;
}

bool downloadRoots(char** bodyOut, size_t* lengthOut) {
  *bodyOut = nullptr;
  *lengthOut = 0;
  char* body = static_cast<char*>(allocBuf(kDownloadMax));
  if (body == nullptr) {
    Serial.println("[tls] no memory for roots.pem");
    return false;
  }

  WiFiClientSecure client;
  client.setCACert(tlsTrustPem());
  HTTPClient https;
  https.setTimeout(20000);
  https.setConnectTimeout(15000);
  https.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  Serial.printf("[tls] GET %s\n", kRootsUrl);
  if (!https.begin(client, kRootsUrl)) {
    Serial.println("[tls] root update failed: begin");
    free(body);
    return false;
  }
  const int code = https.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("[tls] root update failed: HTTP %d\n", code);
    https.end();
    free(body);
    return false;
  }

  WiFiClient* stream = https.getStreamPtr();
  const int expected = https.getSize();
  size_t used = 0;
  const uint32_t deadline = millis() + 20000;
  while (stream != nullptr && millis() < deadline && used + 1 < kDownloadMax) {
    if (!stream->available()) {
      if (!https.connected()) break;
      delay(10);
      continue;
    }
    const int got = stream->read(reinterpret_cast<uint8_t*>(body + used),
                                  kDownloadMax - 1 - used);
    if (got <= 0) break;
    used += static_cast<size_t>(got);
  }
  https.end();
  body[used] = '\0';
  const bool finished =
      findBytes(body, used, "-----END CERTIFICATE-----") != nullptr &&
      findBytes(used > 80 ? body + used - 80 : body,
                used > 80 ? 80 : used, "-----END CERTIFICATE-----") != nullptr;
  if (used < 64 || !finished ||
      (expected > 0 && used != static_cast<size_t>(expected))) {
    Serial.printf("[tls] root update failed: short read %u/%d\n",
                  static_cast<unsigned>(used), expected);
    free(body);
    return false;
  }
  *bodyOut = body;
  *lengthOut = used;
  return true;
}
}  // namespace

const char* tlsTrustPem() {
  ensureCache();
  return gCombined != nullptr ? gCombined : kGoogleRootCa;
}

void tlsTrustRefresh() {
  uint32_t now = 0;
  if (!refreshDue(&now)) return;

  char* body = nullptr;
  size_t length = 0;
  if (!downloadRoots(&body, &length)) {
    postpone(now + kRetryIntervalSeconds);
    return;
  }

  char* extra = nullptr;
  size_t gtsRoots = 0;
  const bool complete = extractNewGtsRoots(body, length, &extra, &gtsRoots);
  free(body);
  if (!complete || (extra != nullptr && !pemParses(extra))) {
    Serial.printf(
        "[tls] root update rejected (%u GTS roots). Built-in roots stay.\n",
        static_cast<unsigned>(gtsRoots));
    free(extra);
    postpone(now + kRetryIntervalSeconds);
    return;
  }

  if (!schedule(now + kSuccessIntervalSeconds, extra)) {
    Serial.println("[tls] could not store downloaded roots");
    free(extra);
    postpone(now + kRetryIntervalSeconds);
    return;
  }
  if (extra == nullptr) {
    Serial.println("[tls] GTS root list matches the built-in certificates");
  } else {
    Serial.printf("[tls] stored %u new GTS root certificate(s)\n",
                  static_cast<unsigned>(countCerts(extra)));
  }
  free(extra);
  dropCache();
}

void tlsTrustClear() {
  Preferences preferences;
  if (preferences.begin(kNamespace, false)) {
    preferences.clear();
    preferences.end();
  }
  dropCache();
}
