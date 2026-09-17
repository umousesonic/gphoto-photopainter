#pragma once

#include <Arduino.h>
#include <Stream.h>
#include <vector>

struct DownloadedImage {
  uint8_t* data = nullptr;
  size_t length = 0;
  String sourceUrl;

  void release() {
    free(data);
    data = nullptr;
    length = 0;
    sourceUrl = "";
  }
};

class GoogleAlbum {
 public:
  bool load(const String& sharedAlbumUrl);
  size_t photoCount() const { return photoIds_.size(); }
  String photoUrl(size_t index) const;
  String randomPhotoUrl(int32_t avoidIndex = -1, int32_t* selected = nullptr);
  String nextPhotoUrl(int32_t lastIndex = -1, int32_t* selected = nullptr);
  bool downloadJpeg(const String& url, DownloadedImage& image);
  const String& lastError() const { return lastError_; }

  bool parse(Stream& stream, size_t maximumBytes = 2U * 1024U * 1024U);

 private:
  bool parseHtml(const char* html, size_t length);
  void collectPhotoIds(const char* html, size_t length, size_t startAt);
  bool addPhotoId(String value);
  void setError(const String& error);

  std::vector<String> photoIds_;
  String lastError_;
};
