#include <Arduino.h>
#include <StreamString.h>
#include <unity.h>

#include "color_lut.h"
#include "display_service.h"
#include "google_album.h"
#include "image_renderer.h"
#include "photo_redirect.h"
#include "yliluoma2.h"

namespace {
uint8_t* testFramebuffer = nullptr;
}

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

void test_photo_redirects_keep_album_and_image_hosts_separate() {
  const String shortUrl = "https://photos.app.goo.gl/example";
  const String albumUrl = "https://photos.google.com/share/example";
  const String imageUrl = "https://lh3.googleusercontent.com/example";
  TEST_ASSERT_EQUAL_STRING(
      albumUrl.c_str(), PhotoRedirect::resolve(shortUrl, albumUrl, true).c_str());
  TEST_ASSERT_EQUAL_STRING(
      albumUrl.c_str(), PhotoRedirect::resolve(albumUrl, "/share/example", true).c_str());
  TEST_ASSERT_EQUAL_STRING(
      imageUrl.c_str(), PhotoRedirect::resolve(imageUrl, "/example", false).c_str());
  TEST_ASSERT_TRUE(PhotoRedirect::resolve(shortUrl, imageUrl, true).isEmpty());
  TEST_ASSERT_TRUE(PhotoRedirect::resolve(imageUrl, albumUrl, false).isEmpty());
}

void test_photo_redirects_reject_missing_and_disallowed_locations() {
  const String from = "https://photos.app.goo.gl/example";
  TEST_ASSERT_TRUE(PhotoRedirect::resolve(from, "", true).isEmpty());
  TEST_ASSERT_TRUE(
      PhotoRedirect::resolve(from, "http://photos.google.com/share/example", true).isEmpty());
  TEST_ASSERT_TRUE(
      PhotoRedirect::resolve(from, "https://example.com/share/example", true).isEmpty());
  TEST_ASSERT_TRUE(
      PhotoRedirect::resolve(from, "//example.com/share/example", true).isEmpty());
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
  TEST_ASSERT_NOT_NULL(testFramebuffer);
  memset(testFramebuffer, 0x11, board::kFramebufferBytes);
  PackedEpaperCanvas canvas(testFramebuffer);
  canvas.drawPixel(0, 0, static_cast<uint16_t>(EpaperColor::kRed));
  canvas.drawPixel(1, 0, static_cast<uint16_t>(EpaperColor::kBlue));
  TEST_ASSERT_EQUAL_HEX8(0x53, testFramebuffer[board::kFramebufferBytes - 1]);
  TEST_ASSERT_EQUAL_HEX8(0x11, testFramebuffer[0]);
}

void test_status_bar_battery_color_thresholds() {
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kRed),
                          static_cast<uint8_t>(statusBarBatteryColor(0)));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kRed),
                          static_cast<uint8_t>(statusBarBatteryColor(19)));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kYellow),
                          static_cast<uint8_t>(statusBarBatteryColor(20)));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kYellow),
                          static_cast<uint8_t>(statusBarBatteryColor(39)));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kGreen),
                          static_cast<uint8_t>(statusBarBatteryColor(40)));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kGreen),
                          static_cast<uint8_t>(statusBarBatteryColor(100)));
}

bool statusBarContainsColor(PackedEpaperCanvas& canvas, EpaperColor color) {
  const uint8_t nibble = static_cast<uint8_t>(color);
  for (int16_t y = 0; y < kStatusBarHeight; ++y) {
    for (int16_t x = 0; x < board::kDisplayWidth; ++x) {
      if (canvas.getColor(x, y) == nibble) return true;
    }
  }
  return false;
}

void test_status_bar_stays_within_20_pixels_and_shows_battery_fill() {
  TEST_ASSERT_NOT_NULL(testFramebuffer);
  PackedEpaperCanvas canvas(testFramebuffer);
  canvas.clear(EpaperColor::kBlue);

  StatusBarInfo info;
  info.timeText = "12:34";
  info.wifiText = "HomeNet  ON";
  info.photoText = "41/301";
  info.batteryPercent = 87;
  drawStatusBar(canvas, info);

  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kWhite),
                          canvas.getColor(8, 0));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kBlue),
                          canvas.getColor(8, kStatusBarHeight));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kBlue),
                          canvas.getColor(400, 40));
  TEST_ASSERT_TRUE(statusBarContainsColor(canvas, EpaperColor::kGreen));

  info.batteryPercent = 30;
  drawStatusBar(canvas, info);
  TEST_ASSERT_TRUE(statusBarContainsColor(canvas, EpaperColor::kYellow));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EpaperColor::kBlue),
                          canvas.getColor(8, kStatusBarHeight));

  info.batteryPercent = 15;
  drawStatusBar(canvas, info);
  TEST_ASSERT_TRUE(statusBarContainsColor(canvas, EpaperColor::kRed));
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

void test_yliluoma2_maps_measured_palette_colors() {
  TEST_ASSERT_TRUE(Yliluoma2::begin());
  TEST_ASSERT_EQUAL_UINT8(0, Yliluoma2::pixel(33, 29, 47, 0, 0));
  TEST_ASSERT_EQUAL_UINT8(1, Yliluoma2::pixel(154, 164, 162, 17, 9));
  TEST_ASSERT_EQUAL_UINT8(6, Yliluoma2::pixel(52, 91, 58, 3, 11));
  TEST_ASSERT_EQUAL_UINT8(5, Yliluoma2::pixel(24, 82, 139, 8, 4));
  TEST_ASSERT_EQUAL_UINT8(3, Yliluoma2::pixel(123, 25, 19, 21, 5));
  TEST_ASSERT_EQUAL_UINT8(2, Yliluoma2::pixel(161, 153, 3, 2, 7));
  Yliluoma2::end();
}

void test_yliluoma2_returns_valid_panel_nibble() {
  TEST_ASSERT_TRUE(Yliluoma2::begin());
  constexpr uint8_t kValid[] = {0, 1, 2, 3, 5, 6};
  for (int16_t y = 0; y < 8; ++y) {
    for (int16_t x = 0; x < 8; ++x) {
      const uint8_t color = Yliluoma2::pixel(180, 90, 40, x, y);
      bool ok = false;
      for (uint8_t valid : kValid) {
        if (color == valid) ok = true;
      }
      TEST_ASSERT_TRUE(ok);
    }
  }
  Yliluoma2::end();
}

void setup() {
  delay(1000);
  testFramebuffer = static_cast<uint8_t*>(ps_malloc(board::kFramebufferBytes));
  UNITY_BEGIN();
  RUN_TEST(test_album_parser_deduplicates_and_strips_transform);
  RUN_TEST(test_album_parser_rejects_missing_photos);
  RUN_TEST(test_photo_redirects_keep_album_and_image_hosts_separate);
  RUN_TEST(test_photo_redirects_reject_missing_and_disallowed_locations);
  RUN_TEST(test_album_parser_finds_photos_without_ij_marker);
  RUN_TEST(test_album_parser_accepts_escaped_pw_urls);
  RUN_TEST(test_album_next_photo_wraps_from_last_index);
  RUN_TEST(test_canvas_packs_even_and_odd_pixels);
  RUN_TEST(test_status_bar_battery_color_thresholds);
  RUN_TEST(test_status_bar_stays_within_20_pixels_and_shows_battery_fill);
  RUN_TEST(test_image_adjustments_identity_and_extremes);
  RUN_TEST(test_color_lut_identity_curves_are_noop);
  RUN_TEST(test_color_lut_luma_scale_matches_tuner);
  RUN_TEST(test_portal_adjustments_apply_after_lut);
  RUN_TEST(test_yliluoma2_maps_measured_palette_colors);
  RUN_TEST(test_yliluoma2_returns_valid_panel_nibble);
  UNITY_END();
  free(testFramebuffer);
  testFramebuffer = nullptr;
}

void loop() {}
