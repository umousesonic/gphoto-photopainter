#include "yliluoma2.h"

#include <math.h>
#include <string.h>

#include <Arduino.h>
#include <esp_heap_caps.h>

namespace Yliluoma2 {
namespace {
// GooDisplay Spectra 6 measured sRGB from OpenDithering spectra6-goodisplay.
// Order matches upstream: black, white, green, blue, red, yellow.
// panel is the nibble the PhotoPainter controller expects.
struct Ink {
  uint8_t r;
  uint8_t g;
  uint8_t b;
  uint8_t panel;
  float luma;
};

Ink inks_[6] = {
    {33, 29, 47, 0},      // black
    {154, 164, 162, 1},   // white
    {52, 91, 58, 6},      // green
    {24, 82, 139, 5},     // blue
    {123, 25, 19, 3},     // red
    {161, 153, 3, 2},     // yellow
};

bool tablesReady_ = false;

constexpr size_t kCacheCap = 32768;
constexpr uint32_t kEmptyKey = 0xFFFFFFFFu;
uint32_t* cacheKeys_ = nullptr;
uint8_t* cacheLists_ = nullptr;

float srgbToLinear(float c) {
  const float v = c * (1.0f / 255.0f);
  if (v <= 0.04045f) return v / 12.92f;
  return powf((v + 0.055f) / 1.055f, 2.4f);
}

void rgbToOklab(float r, float g, float b, float& L, float& a, float& bStar) {
  const float lr = srgbToLinear(r);
  const float lg = srgbToLinear(g);
  const float lb = srgbToLinear(b);
  float l = 0.4122214708f * lr + 0.5363325363f * lg + 0.0514459929f * lb;
  float m = 0.2119034982f * lr + 0.6806995451f * lg + 0.1073969566f * lb;
  float s = 0.0883024619f * lr + 0.2817188376f * lg + 0.6299787005f * lb;
  l = cbrtf(l);
  m = cbrtf(m);
  s = cbrtf(s);
  L = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
  a = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
  bStar = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

float rec709Luminance(uint8_t r, uint8_t g, uint8_t b) {
  return 0.2126729f * srgbToLinear(static_cast<float>(r)) +
         0.7151522f * srgbToLinear(static_cast<float>(g)) +
         0.0721750f * srgbToLinear(static_cast<float>(b));
}

float deltaEOklab(float L1, float a1, float b1, float r2, float g2, float b2) {
  float L2, a2, b2s;
  rgbToOklab(r2, g2, b2, L2, a2, b2s);
  const float dL = L1 - L2;
  const float da = a1 - a2;
  const float db = b1 - b2s;
  return dL * dL + da * da + db * db;
}

void ensureTables() {
  if (tablesReady_) return;
  for (Ink& ink : inks_) {
    ink.luma = rec709Luminance(ink.r, ink.g, ink.b);
  }
  tablesReady_ = true;
}

uint32_t cacheKey(uint8_t r, uint8_t g, uint8_t b) {
  return (static_cast<uint32_t>(r >> 2) << 12) |
         (static_cast<uint32_t>(g >> 2) << 6) | static_cast<uint32_t>(b >> 2);
}

size_t hashSlot(uint32_t key) {
  return static_cast<size_t>((key * 2654435761u) >> 17) & (kCacheCap - 1);
}

void buildCandidateList(uint8_t tr, uint8_t tg, uint8_t tb, uint8_t* list) {
  yield();
  float targetL, targetA, targetB;
  rgbToOklab(static_cast<float>(tr), static_cast<float>(tg),
             static_cast<float>(tb), targetL, targetA, targetB);

  float sumR = 0.0f;
  float sumG = 0.0f;
  float sumB = 0.0f;
  for (int i = 0; i < 64; ++i) {
    const float denom = static_cast<float>(i + 1);
    int best = 0;
    float bestDist = 1.0e30f;
    for (int p = 0; p < 6; ++p) {
      const float avgR = (sumR + inks_[p].r) / denom;
      const float avgG = (sumG + inks_[p].g) / denom;
      const float avgB = (sumB + inks_[p].b) / denom;
      const float d = deltaEOklab(targetL, targetA, targetB, avgR, avgG, avgB);
      if (d < bestDist) {
        bestDist = d;
        best = p;
      }
    }
    list[i] = static_cast<uint8_t>(best);
    sumR += inks_[best].r;
    sumG += inks_[best].g;
    sumB += inks_[best].b;
  }

  for (int i = 1; i < 64; ++i) {
    const uint8_t value = list[i];
    const float luma = inks_[value].luma;
    int j = i;
    while (j > 0 && inks_[list[j - 1]].luma > luma) {
      list[j] = list[j - 1];
      --j;
    }
    list[j] = value;
  }
}

const uint8_t* candidatesFor(uint8_t r, uint8_t g, uint8_t b) {
  const uint32_t key = cacheKey(r, g, b);
  if (cacheKeys_ != nullptr && cacheLists_ != nullptr) {
    size_t slot = hashSlot(key);
    for (int probe = 0; probe < 8; ++probe) {
      const uint32_t stored = cacheKeys_[slot];
      if (stored == key) {
        return cacheLists_ + slot * 64;
      }
      if (stored == kEmptyKey) {
        buildCandidateList(r, g, b, cacheLists_ + slot * 64);
        cacheKeys_[slot] = key;
        return cacheLists_ + slot * 64;
      }
      slot = (slot + 1) & (kCacheCap - 1);
    }
  }

  static uint8_t scratch[64];
  buildCandidateList(r, g, b, scratch);
  return scratch;
}

float ign(int16_t x, int16_t y) {
  float n = fmodf(0.06711056f * static_cast<float>(x) +
                      0.00583715f * static_cast<float>(y),
                  1.0f);
  if (n < 0.0f) n += 1.0f;
  n = fmodf(52.9829189f * n, 1.0f);
  if (n < 0.0f) n += 1.0f;
  return n;
}

void* allocPsram(size_t bytes) {
  void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p == nullptr) p = malloc(bytes);
  return p;
}
}  // namespace

bool begin() {
  ensureTables();
  end();
  cacheKeys_ = static_cast<uint32_t*>(allocPsram(kCacheCap * sizeof(uint32_t)));
  cacheLists_ = static_cast<uint8_t*>(allocPsram(kCacheCap * 64));
  if (cacheKeys_ == nullptr || cacheLists_ == nullptr) {
    end();
    return true;
  }
  for (size_t i = 0; i < kCacheCap; ++i) cacheKeys_[i] = kEmptyKey;
  return true;
}

void end() {
  free(cacheKeys_);
  free(cacheLists_);
  cacheKeys_ = nullptr;
  cacheLists_ = nullptr;
}

uint8_t pixel(uint8_t red, uint8_t green, uint8_t blue, int16_t x, int16_t y) {
  ensureTables();
  const uint8_t* list = candidatesFor(red, green, blue);
  int index = static_cast<int>(ign(x, y) * 64.0f);
  if (index < 0) index = 0;
  if (index > 63) index = 63;
  return inks_[list[index]].panel;
}
}  // namespace Yliluoma2
