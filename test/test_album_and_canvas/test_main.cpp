#include <Arduino.h>
#include <StreamString.h>
#include <unity.h>

#include "display_service.h"
#include "google_album.h"
#include "image_renderer.h"

void test_album_parser_deduplicates_and_strips_transform() {
  StreamString fixture;
  fixture.print(
      R"(<html>id="_ij")"
      R"(",["https://lh3.googleusercontent.com/AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=w100-h100")"
      R"(",["https://lh3.googleusercontent.com/BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB")"
      R"(",["https://lh3.googleusercontent.com/AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=w200-h200"</html>)");

  GoogleAlbum album;
  TEST_ASSERT_TRUE(album.parse(fixture, 4096));
  TEST_ASSERT_EQUAL_UINT32(2, album.photoCount());
  TEST_ASSERT_EQUAL_STRING(
      "https://lh3.googleusercontent.com/"
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=w800-h480-c",
      album.photoUrl(0).c_str());
}

void test_album_parser_rejects_missing_photos() {
  StreamString fixture;
  fixture.print("<html>no photos here</html>");
  GoogleAlbum album;
  TEST_ASSERT_FALSE(album.parse(fixture, 4096));
  TEST_ASSERT_EQUAL_UINT32(0, album.photoCount());
}

void test_album_parser_finds_photos_without_ij_marker() {
  StreamString fixture;
  fixture.print(
      R"(<html>",["https://lh3.googleusercontent.com/CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC"</html>)");
  GoogleAlbum album;
  TEST_ASSERT_TRUE(album.parse(fixture, 4096));
  TEST_ASSERT_EQUAL_UINT32(1, album.photoCount());
}

void test_album_parser_accepts_escaped_pw_urls() {
  StreamString fixture;
  fixture.print(
      R"(<html>id="_ij" https:\/\/lh3.googleusercontent.com\/pw\/)"
      R"(DDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDD=w100-h100</html>)");
  GoogleAlbum album;
  TEST_ASSERT_TRUE(album.parse(fixture, 4096));
  TEST_ASSERT_EQUAL_UINT32(1, album.photoCount());
  TEST_ASSERT_EQUAL_STRING(
      "https://lh3.googleusercontent.com/"
      "pw/DDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDD=w800-h480-c",
      album.photoUrl(0).c_str());
}

void test_album_next_photo_wraps_from_last_index() {
  StreamString fixture;
  fixture.print(
      R"(<html>id="_ij")"
      R"(",["https://lh3.googleusercontent.com/AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA")"
      R"(",["https://lh3.googleusercontent.com/BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB")"
      R"(</html>)");
  GoogleAlbum album;
  TEST_ASSERT_TRUE(album.parse(fixture, 4096));
  int32_t selected = -1;
  TEST_ASSERT_EQUAL_STRING(album.photoUrl(0).c_str(),
                           album.nextPhotoUrl(-1, &selected).c_str());
  TEST_ASSERT_EQUAL_INT32(0, selected);
  TEST_ASSERT_EQUAL_STRING(album.photoUrl(1).c_str(),
                           album.nextPhotoUrl(0, &selected).c_str());
  TEST_ASSERT_EQUAL_INT32(1, selected);
  TEST_ASSERT_EQUAL_STRING(album.photoUrl(0).c_str(),
                           album.nextPhotoUrl(1, &selected).c_str());
  TEST_ASSERT_EQUAL_INT32(0, selected);
}

void test_canvas_packs_even_and_odd_pixels() {
  static uint8_t bytes[board::kFramebufferBytes];
  memset(bytes, 0x11, sizeof(bytes));
  PackedEpaperCanvas canvas(bytes);
  canvas.drawPixel(0, 0, static_cast<uint16_t>(EpaperColor::kRed));
  canvas.drawPixel(1, 0, static_cast<uint16_t>(EpaperColor::kBlue));
  TEST_ASSERT_EQUAL_HEX8(0x53, bytes[board::kFramebufferBytes - 1]);
  TEST_ASSERT_EQUAL_HEX8(0x11, bytes[0]);
}

void test_image_adjustments_identity_and_extremes() {
  uint8_t red = 200;
  uint8_t green = 80;
  uint8_t blue = 40;
  ImageRenderer::adjustRgb(red, green, blue, 100, 100, 100);
  TEST_ASSERT_EQUAL_UINT8(200, red);
  TEST_ASSERT_EQUAL_UINT8(80, green);
  TEST_ASSERT_EQUAL_UINT8(40, blue);

  red = 100;
  green = 100;
  blue = 100;
  ImageRenderer::adjustRgb(red, green, blue, 200, 100, 100);
  TEST_ASSERT_EQUAL_UINT8(200, red);
  TEST_ASSERT_EQUAL_UINT8(200, green);
  TEST_ASSERT_EQUAL_UINT8(200, blue);

  red = 200;
  green = 0;
  blue = 0;
  ImageRenderer::adjustRgb(red, green, blue, 100, 100, 0);
  TEST_ASSERT_EQUAL_UINT8(red, green);
  TEST_ASSERT_EQUAL_UINT8(green, blue);

  red = 255;
  green = 255;
  blue = 255;
  ImageRenderer::adjustRgb(red, green, blue, 100, 0, 100);
  TEST_ASSERT_EQUAL_UINT8(128, red);
  TEST_ASSERT_EQUAL_UINT8(128, green);
  TEST_ASSERT_EQUAL_UINT8(128, blue);
}

void setup() {
  delay(1000);
  UNITY_BEGIN();
  RUN_TEST(test_album_parser_deduplicates_and_strips_transform);
  RUN_TEST(test_album_parser_rejects_missing_photos);
  RUN_TEST(test_album_parser_finds_photos_without_ij_marker);
  RUN_TEST(test_album_parser_accepts_escaped_pw_urls);
  RUN_TEST(test_album_next_photo_wraps_from_last_index);
  RUN_TEST(test_canvas_packs_even_and_odd_pixels);
  RUN_TEST(test_image_adjustments_identity_and_extremes);
  UNITY_END();
}

void loop() {}
