#include <Arduino.h>
#include <StreamString.h>
#include <unity.h>

#include "color_lut.h"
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

void test_color_lut_identity_curves_are_noop() {
  TEST_ASSERT_FALSE(ColorLut::hasCurves());
  TEST_ASSERT_FALSE(ColorLut::ownsAdjustments());
  uint8_t red = 200;
  uint8_t green = 80;
  uint8_t blue = 40;
  ColorLut::applyCurves(red, green, blue);
  TEST_ASSERT_EQUAL_UINT8(200, red);
  TEST_ASSERT_EQUAL_UINT8(80, green);
  TEST_ASSERT_EQUAL_UINT8(40, blue);
}

void test_color_lut_luma_scale_matches_tuner() {
  uint8_t lut[256];
  for (int i = 0; i < 256; ++i) {
    lut[i] = static_cast<uint8_t>(i / 2);
  }
  uint8_t red = 200;
  uint8_t green = 40;
  uint8_t blue = 80;
  ColorLut::applyLumaLut(red, green, blue, lut);
  TEST_ASSERT_EQUAL_UINT8(100, red);
  TEST_ASSERT_EQUAL_UINT8(20, green);
  TEST_ASSERT_EQUAL_UINT8(40, blue);
}

void test_portal_adjustments_apply_after_lut() {
  uint8_t red = 80;
  uint8_t green = 80;
  uint8_t blue = 80;
  ImageRenderer::adjustRgb(red, green, blue, ColorLut::brightness(),
                           ColorLut::contrast(), ColorLut::saturation());
  ColorLut::applyCurves(red, green, blue);
  TEST_ASSERT_EQUAL_UINT8(80, red);
  ImageRenderer::adjustRgb(red, green, blue, 150, 100, 100);
  TEST_ASSERT_EQUAL_UINT8(120, red);
  TEST_ASSERT_EQUAL_UINT8(120, green);
  TEST_ASSERT_EQUAL_UINT8(120, blue);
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
  RUN_TEST(test_color_lut_identity_curves_are_noop);
  RUN_TEST(test_color_lut_luma_scale_matches_tuner);
  RUN_TEST(test_portal_adjustments_apply_after_lut);
  UNITY_END();
}

void loop() {}
