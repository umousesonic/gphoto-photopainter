#pragma once

#include <Arduino.h>

namespace PhotoRedirect {
constexpr unsigned kMaximumHops = 8;
constexpr char kImagePrefix[] = "https://lh3.googleusercontent.com/";

inline bool isAllowed(const String& url, bool album) {
  if (album ? !(url.startsWith("https://photos.app.goo.gl/") ||
                url.startsWith("https://photos.google.com/"))
            : !url.startsWith(kImagePrefix)) {
    return false;
  }
  for (size_t i = 0; i < url.length(); ++i) {
    const unsigned char c = url[i];
    if (c <= ' ' || c == 0x7f || c == '\\') return false;
  }
  return true;
}

inline String resolve(const String& from, const String& location, bool album) {
  if (location.isEmpty() || location.startsWith("//")) return "";
  const String next = location[0] == '/'
                          ? from.substring(0, from.indexOf('/', 8)) + location
                          : location;
  return isAllowed(next, album) ? next : String();
}
}  // namespace PhotoRedirect
