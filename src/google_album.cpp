#include "google_album.h"

#include <cstring>

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>

#include "board_config.h"
#include "tls_trust.h"
#include "photo_redirect.h"

// Public shared-album scrape: decode the HTML body (chunked or not), then
// reconstruct lh3 URLs as =w800-h480-c. id="_ij" is a hint, not a hard gate.
namespace {
using PhotoRedirect::kImagePrefix;
constexpr char kLh3Host[] = "lh3.googleusercontent.com";
constexpr char kSeekPattern[] = "id=\"_ij\"";
constexpr char kSeekPatternSingle[] = "id='_ij'";
constexpr char kBrowserUserAgent[] =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like "
    "Gecko) Chrome/120.0.0.0 Safari/537.36";
constexpr size_t kPhotoLimit = 4096;
constexpr size_t kPhotoIdMax = 512;
constexpr size_t kPhotoIdMin = 20;
constexpr uint16_t kHttpTimeoutMs = 60000;
constexpr int32_t kConnectTimeoutMs = 20000;
constexpr size_t kMaximumHtmlBytes = 2U * 1024U * 1024U;
constexpr size_t kMaximumJpegBytes = 2U * 1024U * 1024U;
constexpr uint32_t kAlbumRetryDelayMs = 250;
constexpr uint32_t kFirstByteWaitMs = 15000;
constexpr uint32_t kIdleWaitMs = 400;

WiFiClientSecure* googleClient() {
  static WiFiClientSecure* client = nullptr;
  if (client == nullptr) client = new WiFiClientSecure;
  client->setCACert(tlsTrustPem());
  return client;
}

void configureHttps(HTTPClient& https, bool htmlDocument) {
  https.setTimeout(kHttpTimeoutMs);
  https.setConnectTimeout(kConnectTimeoutMs);
  https.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  https.setReuse(false);
  https.setUserAgent(kBrowserUserAgent);
  https.setAcceptEncoding("identity");
  if (htmlDocument) {
    https.addHeader(
        "Accept",
        "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
  } else {
    https.addHeader("Accept", "image/jpeg,image/*,*/*;q=0.8");
  }
}

const char* getWithRedirects(HTTPClient& https, WiFiClientSecure& client,
                             String url, bool album, int& status) {
  if (!PhotoRedirect::isAllowed(url, album)) return "unexpected photo URL";
  for (unsigned hop = 0;; ++hop) {
    if (!https.begin(client, url)) return "HTTPS begin failed";
    configureHttps(https, album);
    const char* headers[] = {"Location", "Transfer-Encoding"};
    https.collectHeaders(headers, album ? 2 : 1);
    status = https.GET();
    if (status != 301 && status != 302 && status != 303 && status != 307 &&
        status != 308) {
      return nullptr;
    }

    const String location = https.header("Location");
    https.end();
    if (hop == PhotoRedirect::kMaximumHops) return "too many photo redirects";
    url = PhotoRedirect::resolve(url, location, album);
    if (url.isEmpty()) return "blocked photo redirect";
  }
}

const char* findBytes(const char* hay, size_t hayLen, const char* needle) {
  const size_t needleLen = strlen(needle);
  if (needleLen == 0 || hayLen < needleLen) return nullptr;
  const char* end = hay + hayLen - needleLen + 1;
  for (const char* p = hay; p < end; ++p) {
    if (*p != needle[0]) continue;
    if (memcmp(p, needle, needleLen) == 0) return p;
  }
  return nullptr;
}

bool htmlLooksComplete(const uint8_t* data, size_t length) {
  if (length < 7) return false;
  const size_t window = length < 64 ? length : 64;
  const char* start = reinterpret_cast<const char*>(data + length - window);
  return findBytes(start, window, "</html>") != nullptr ||
         findBytes(start, window, "</HTML>") != nullptr;
}

class BoundedBuffer : public Stream {
 public:
  explicit BoundedBuffer(size_t cap) : cap_(cap) {
    data_ = static_cast<uint8_t*>(
        heap_caps_malloc(cap + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (data_ == nullptr) data_ = static_cast<uint8_t*>(malloc(cap + 1));
  }
  ~BoundedBuffer() { free(data_); }

  bool valid() const { return data_ != nullptr; }
  const char* c_str() {
    if (data_ != nullptr) data_[len_] = 0;
    return reinterpret_cast<const char*>(data_);
  }
  size_t length() const { return len_; }

  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* buf, size_t size) override {
    if (data_ == nullptr || buf == nullptr || size == 0) return 0;
    const size_t room = cap_ - len_;
    const size_t n = size < room ? size : room;
    memcpy(data_ + len_, buf, n);
    len_ += n;
    return n;
  }
  int available() override { return static_cast<int>(len_ - pos_); }
  int read() override {
    if (pos_ >= len_) return -1;
    return data_[pos_++];
  }
  int peek() override {
    if (pos_ >= len_) return -1;
    return data_[pos_];
  }
  void flush() override {}

 private:
  uint8_t* data_ = nullptr;
  size_t cap_ = 0;
  size_t len_ = 0;
  size_t pos_ = 0;
};

String extractPhotoId(String value) {
  if (value.startsWith(kImagePrefix)) {
    value.remove(0, strlen(kImagePrefix));
  }
  const int transform = value.indexOf('=');
  if (transform > 0) value.remove(transform);
  value.trim();
  return value;
}

char unescapeAt(const char* p, const char* end, const char*& next) {
  next = p + 1;
  if (p >= end) return 0;
  if (*p != '\\' || next >= end) return *p;
  const char escaped = *next;
  if (escaped == '/' || escaped == '"' || escaped == '\'' || escaped == '\\') {
    next = p + 2;
    return escaped;
  }
  return *p;
}

const char* skipHostSlash(const char* p, const char* end) {
  const char* next = p;
  char c = unescapeAt(p, end, next);
  if (c == '/') return next;
  return p;
}
}  // namespace

void GoogleAlbum::setError(const String& error) {
  lastError_ = error;
  Serial.printf("[album] %s\n", error.c_str());
}

bool GoogleAlbum::addPhotoId(String value) {
  value = extractPhotoId(value);
  if (value.length() < kPhotoIdMin || value.length() >= kPhotoIdMax) {
    return false;
  }
  if (value.startsWith("a/") || value.startsWith("a-/") ||
      value.startsWith("proxy/")) {
    return false;
  }
  if (value.indexOf('.') >= 0) return false;
  for (const String& existing : photoIds_) {
    if (existing == value) return false;
  }
  photoIds_.push_back(value);
  return true;
}

void GoogleAlbum::collectPhotoIds(const char* html, size_t length,
                                 size_t startAt) {
  if (html == nullptr || startAt >= length) return;
  const char* const end = html + length;
  const char* search = html + startAt;
  while (photoIds_.size() < kPhotoLimit) {
    const char* host = findBytes(search, static_cast<size_t>(end - search),
                                 kLh3Host);
    if (host == nullptr) break;
    const char* p = skipHostSlash(host + strlen(kLh3Host), end);
    String id;
    id.reserve(96);
    while (p < end && id.length() < kPhotoIdMax - 1) {
      const char* next = p;
      const char c = unescapeAt(p, end, next);
      p = next;
      if (c == 0) break;
      if (c == '"' || c == '\'' || c == '<' || c == '>' || c == ' ' ||
          c == '\n' || c == '\r' || c == '\t' || c == ']' || c == ')' ||
          c == '?' || c == '#' || c == '&' || c == '=') {
        break;
      }
      id += c;
    }
    addPhotoId(id);
    search = p;
  }
}

bool GoogleAlbum::parseHtml(const char* html, size_t length) {
  photoIds_.clear();
  if (html == nullptr || length == 0) {
    setError("empty Google Photos HTML");
    return false;
  }

  const char* seek = findBytes(html, length, kSeekPattern);
  if (seek == nullptr) seek = findBytes(html, length, kSeekPatternSingle);
  const size_t seekAt =
      seek == nullptr ? 0 : static_cast<size_t>(seek - html);
  Serial.printf("[album] HTML %u bytes, id=\"_ij\" %s\n",
                static_cast<unsigned>(length),
                seek != nullptr ? "found" : "missing (scanning lh3 anyway)");

  if (seek != nullptr) {
    collectPhotoIds(html, length, seekAt);
  }
  if (photoIds_.empty()) {
    collectPhotoIds(html, length, 0);
  }

  size_t pwCount = 0;
  for (const String& id : photoIds_) {
    if (id.startsWith("pw/")) ++pwCount;
  }
  if (pwCount > 0 && pwCount < photoIds_.size()) {
    std::vector<String> onlyPw;
    onlyPw.reserve(pwCount);
    for (const String& id : photoIds_) {
      if (id.startsWith("pw/")) onlyPw.push_back(id);
    }
    photoIds_.swap(onlyPw);
  }

  Serial.print(photoIds_.size());
  Serial.println(F(" photo ID added."));
  if (photoIds_.empty()) {
    setError("no Google image URLs found; album must be publicly shared");
    return false;
  }
  return true;
}

bool GoogleAlbum::parse(Stream& stream, size_t maximumBytes) {
  photoIds_.clear();
  if (maximumBytes < 64) maximumBytes = 64;
  if (maximumBytes > kMaximumHtmlBytes) maximumBytes = kMaximumHtmlBytes;

  BoundedBuffer body(maximumBytes);
  if (!body.valid()) {
    setError("album HTML buffer allocate failed");
    return false;
  }

  const uint32_t started = millis();
  uint32_t lastDataMs = started;
  bool gotData = false;
  while (body.length() < maximumBytes) {
    const int avail = stream.available();
    if (avail > 0) {
      uint8_t tmp[512];
      const size_t want =
          static_cast<size_t>(avail) < sizeof(tmp) ? static_cast<size_t>(avail)
                                                   : sizeof(tmp);
      const size_t room = maximumBytes - body.length();
      const size_t nWant = want < room ? want : room;
      const size_t n = stream.readBytes(tmp, nWant);
      if (n == 0) {
        delay(10);
        continue;
      }
      body.write(tmp, n);
      gotData = true;
      lastDataMs = millis();
      continue;
    }
    if (!gotData) {
      if (millis() - started > kFirstByteWaitMs) break;
    } else if (htmlLooksComplete(
                   reinterpret_cast<const uint8_t*>(body.c_str()),
                   body.length()) ||
               millis() - lastDataMs > kIdleWaitMs) {
      break;
    }
    delay(20);
  }

  return parseHtml(body.c_str(), body.length());
}

bool GoogleAlbum::load(const String& sharedAlbumUrl) {
  photoIds_.clear();
  if (WiFi.status() != WL_CONNECTED) {
    setError("Wi-Fi disconnected before album request");
    return false;
  }
  if (sharedAlbumUrl.startsWith(kImagePrefix)) {
    if (!addPhotoId(sharedAlbumUrl)) {
      setError("direct lh3 image URL is invalid or too short");
      return false;
    }
    Serial.println("[album] using direct lh3 image URL");
    return true;
  }

  WiFiClientSecure* client = googleClient();
  for (bool retried = false;; retried = true) {
    HTTPClient https;
    int httpCode = 0;
    if (const char* error =
            getWithRedirects(https, *client, sharedAlbumUrl, true, httpCode)) {
      setError(error);
      return false;
    }
    if (httpCode != HTTP_CODE_OK) {
      setError(String("[HTTPS] GET... failed, error: ") +
               https.errorToString(httpCode) + " (" + httpCode + ")");
      https.end();
      return false;
    }
    const int expected = https.getSize();
    if (expected > static_cast<int>(kMaximumHtmlBytes)) {
      https.end();
      setError("album HTML exceeds the download size limit");
      return false;
    }
    const String encoding = https.header("Transfer-Encoding");
    BoundedBuffer body(kMaximumHtmlBytes);
    if (!body.valid()) {
      https.end();
      setError("album HTML buffer allocate failed");
      return false;
    }
    const uint32_t started = millis();
    const int written = https.writeToStream(&body);
    https.end();
    Serial.printf(
        "[album] HTTP %d, transfer %s, HTML %u/%d bytes, "
        "result %d (%u ms)\n",
        httpCode, encoding.isEmpty() ? "identity" : encoding.c_str(),
        static_cast<unsigned>(body.length()), expected, written,
        static_cast<unsigned>(millis() - started));
    if (written < 0) {
      Serial.printf("[album] Wi-Fi status %d, RSSI %d dBm\n", WiFi.status(),
                    WiFi.RSSI());
      if (!retried && (written == HTTPC_ERROR_READ_TIMEOUT ||
                       written == HTTPC_ERROR_CONNECTION_LOST ||
                       written == HTTPC_ERROR_NOT_CONNECTED)) {
        Serial.println("[album] retrying HTML download on a fresh connection");
        delay(kAlbumRetryDelayMs);
        continue;
      }
      setError(String("[HTTPS] HTML transfer failed: ") +
               https.errorToString(written) + " (" + written + ")");
      return false;
    }
    if (written == 0) {
      setError("[HTTPS] empty album HTML");
      return false;
    }
    return parseHtml(body.c_str(), body.length());
  }
}

String GoogleAlbum::photoUrl(size_t index) const {
  if (index >= photoIds_.size()) return "";
  return String(kImagePrefix) + photoIds_[index] + "=w" +
         String(board::kDisplayWidth) + "-h" + String(board::kDisplayHeight) +
         "-c";
}

String GoogleAlbum::randomPhotoUrl(int32_t avoidIndex, int32_t* selected) {
  if (photoIds_.empty()) return "";
  int32_t index = random(static_cast<long>(photoIds_.size()));
  if (photoIds_.size() > 1 && index == avoidIndex) {
    index = (index + 1) % photoIds_.size();
  }
  if (selected != nullptr) *selected = index;
  return photoUrl(index);
}

String GoogleAlbum::nextPhotoUrl(int32_t lastIndex, int32_t* selected) {
  if (photoIds_.empty()) return "";
  int32_t index = 0;
  if (lastIndex >= 0 &&
      static_cast<size_t>(lastIndex) < photoIds_.size()) {
    index = (lastIndex + 1) % static_cast<int32_t>(photoIds_.size());
  }
  if (selected != nullptr) *selected = index;
  return photoUrl(index);
}

bool GoogleAlbum::downloadJpeg(const String& url, DownloadedImage& image) {
  image.release();
  if (WiFi.status() != WL_CONNECTED) {
    setError("Wi-Fi disconnected before photo request");
    return false;
  }

  WiFiClientSecure* client = googleClient();
  HTTPClient https;
  int httpCode = 0;
  if (const char* error = getWithRedirects(https, *client, url, false, httpCode)) {
    setError(error);
    return false;
  }

  Serial.print(F("[HTTP] GET... code: "));
  Serial.println(httpCode);
  if (httpCode != HTTP_CODE_OK) {
    setError(String("[HTTP] GET... failed, error: ") +
             https.errorToString(httpCode) + " (" + httpCode + ")");
    https.end();
    return false;
  }

  const int len = https.getSize();
  Serial.print(F("[HTTP] size: "));
  Serial.println(len);
  size_t cap = kMaximumJpegBytes;
  if (len > 0) {
    if (static_cast<size_t>(len) > kMaximumJpegBytes) {
      setError("Unknow content size: " + String(len));
      https.end();
      return false;
    }
    cap = static_cast<size_t>(len);
  }

  BoundedBuffer jpeg(cap);
  if (!jpeg.valid()) {
    https.end();
    setError("photoBuf allocate failed!");
    return false;
  }
  const int written = https.writeToStream(&jpeg);
  https.end();
  Serial.print(F("Photo buffer read: "));
  Serial.print(jpeg.length());
  Serial.print('/');
  Serial.println(len);
  if (written <= 0) {
    setError(String("JPEG transfer ended early (") + written + ")");
    return false;
  }
  if (len > 0 && jpeg.length() != static_cast<size_t>(len)) {
    setError("JPEG transfer ended early");
    return false;
  }
  if (jpeg.length() < 2 ||
      memcmp(jpeg.c_str(), "\xff\xd8", 2) != 0) {
    setError("downloaded body is not a JPEG");
    return false;
  }

  uint8_t* photoBuf = static_cast<uint8_t*>(
      heap_caps_malloc(jpeg.length(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (photoBuf == nullptr) photoBuf = static_cast<uint8_t*>(malloc(jpeg.length()));
  if (photoBuf == nullptr) {
    setError("photoBuf allocate failed!");
    return false;
  }
  memcpy(photoBuf, jpeg.c_str(), jpeg.length());
  image.data = photoBuf;
  image.length = jpeg.length();
  image.sourceUrl = url;
  Serial.printf("[album] downloaded %u-byte JPEG\n",
                static_cast<unsigned>(image.length));
  return true;
}
