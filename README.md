# ESP32-S3 PhotoPainter

Clean PlatformIO/Arduino firmware for the Waveshare ESP32-S3 PhotoPainter
board (16 MB flash, 8 MB OPI PSRAM) and its 800×480 six-color e-paper panel.

## Important Google Photos limitation

This firmware uses a **public Google Photos shared link** and parses Google's
web page. It does not use OAuth. Google removed official read access to
existing user albums from the Photos Library API on March 31, 2025, and the
replacement Picker API only grants temporary access to manually selected
items. Public-page parsing is unsupported by Google and may need maintenance
if the page format changes.

Only use an album that you intentionally made public. Anyone with its URL can
view it.

## Confirmed board pin map

- E-paper: DC 8, CS 9, SCK 10, MOSI 11, reset 12, busy 13
- Buttons: Boot 0, Key 4, active low
- PCF85063 interrupt: GPIO 6, active-low/open-drain
- I2C: SDA 47, SCL 48
- PCF85063: address `0x51`
- AXP2101: address `0x34`

The firmware uses ESP deep sleep. It does not enable the reference project's
unverified AXP2101 rail-shutdown sleep routine.

Before ESP deep sleep, the e-paper controller receives Waveshare's documented
sequence: power off (`0x02`, `0x00`), wait for BUSY, then deep sleep (`0x07`,
`0xA5`). The next wake performs the required hardware reset and full panel
initialization.

## Build environments

Install PlatformIO, connect the board, then use one environment at a time.
`platformio.ini` pins pioarduino 55.03.311 (Arduino-ESP32 3.3.11 / ESP-IDF 5.5.5).
Official PlatformIO `espressif32` 6.x remains Arduino-ESP32 2.x.

```sh
pio run -e stage3 -t upload
pio device monitor
```

- `stage3` (default): captive configuration and public-album/JPEG download proof.
- `stage4`: retrieve, decode, dither, and display one photo.
- `release`: complete periodic photo-frame state machine.
- `stage1`: panel/PSRAM text proof; does not sleep.
- `stage2-pcf`: 5-second PCF85063 GPIO6 alarm test.
- `stage2-esp`: 5-second ESP deep-sleep RTC timer test.
- `stage2-backup`: PCF85063 primary plus a later ESP timer fallback.
- `nettest`: backup Wi-Fi/HTTP/HTTPS diagnostic; not part of the photo workflow.
- `partial`: color-band full refresh, then UI overlay partial updates.
- `counter`: white screen, then a RAM-only ticking counter with no refresh.

The generic `esp32-s3-devkitc-1` board definition is overridden for 16 MB QIO
flash and OPI PSRAM. If the first boot reports no PSRAM, verify that the fitted
ESP32-S3 module uses OPI PSRAM and compare its flash mode against the board
schematic before changing `board_build.arduino.memory_type`.

## Stage-by-stage hardware checks

### 1. Display

Flash `stage1`. Serial should report 16 MB flash, 8 MB PSRAM, AXP2101 status,
and `epaper initialized 800x480`. The panel should show `STAGE 1: DISPLAY OK`.
A panel busy condition fails after 45 seconds instead of hanging forever.

### Partial refresh (backup)

Flash `partial` to prove UI overlays. The panel first paints six color bands
with a full refresh, then draws three `showMessage` boxes using command
`0x83`. The bands below the box must stay put, and serial
`[partial-demo]` lines compare full vs overlay time. KEY adds another
overlay; BOOT restores the color-band background. The photo workflow does
not depend on this target.

### No-refresh counter (backup)

Flash `counter` to push pixels without the full-color waveform. One full
refresh clears the panel to white and leaves the controller powered. Each
tick writes SRAM (`0x10`) then issues `0x12` DRF — the only command that
moves particles — after selecting Good Display's short OTP LUT (`0xE0` /
`0xE6` / `0xA5`). RAM-only `0x10` writes are not visible. Serial
`[counter-demo]` / `[epaper] 0x12 push` lines report each step time. KEY
steps immediately; BOOT runs the full-color waveform on the number for
comparison.

### Network stack (backup)

Flash `nettest` only when isolating Wi-Fi from Google Photos. It uses the same
station radio setup as Stage 3 (802.11b/g/n HT20, modem sleep off, DNS
`8.8.8.8` / `1.1.1.1`), then ICMP-pings the gateway and `8.8.8.8` before HTTP
and HTTPS. The photo workflow does not depend on this target. Hold BOOT 5
seconds to erase saved Wi-Fi. Serial lines are prefixed `[nettest]`.

### 2. Wake sources

Test `stage2-esp` first. The display should alternate background and increment
`WAKE #` every five seconds. Then test `stage2-pcf` and verify serial reports a
PCF85063 alarm and the screen reports `PCF85063 RTC`.

Boot (GPIO0) and Key (GPIO4) are always EXT1 wake sources. In
`stage2-backup`, the ESP fallback is deliberately armed at least 30 seconds
after the PCF alarm so the source is unambiguous. The retained counter resets
after complete power loss.

If PCF wake fails:

1. Verify GPIO6 is high while idle and goes low on alarm.
2. Verify I2C device `0x51` is detected on GPIO47/48.
3. Confirm the board uses the PCF85063 variant with second-alarm register
   `0x0B`.
4. Use `stage2-esp` until the hardware path is corrected.

### 3. Configuration and retrieval

Flash `stage3`. On missing configuration, or whenever Boot wakes the device,
the panel displays:

- AP: `PhotoPainter-XXXX`
- Password: `paintphotos`
- Portal: `http://192.168.4.1`

BOOT is monitored while the firmware is awake as well as during deep sleep.
Briefly press and release it to overlay a 20-pixel status bar on the current
photo: time and Wi-Fi on the left, photo index in the center, and battery on
the right. After a 150 ms debounce the firmware queues that overlay at the
next safe checkpoint, or shows it immediately on a Boot wake, then sleeps
again without opening the portal. This works during Wi-Fi retries.

To completely clear configuration, hold BOOT for at least five seconds after
the status bar appears, then release it. A brief press only shows the status
bar; the wake press itself never erases settings. After that dedicated hold,
the firmware erases both the PhotoPainter Preferences namespace and Arduino's
saved Wi-Fi credentials, then opens an empty configuration portal. A
cold/power-on reset does not erase NVS; wake reason and configuration
persistence are intentionally separate.

Choose Wi-Fi, paste a **public** `https://photos.app.goo.gl/...` or
`https://photos.google.com/share/...` URL, and set a refresh period from 60 to
2,332,800 seconds (27 days). Wi-Fi credentials are stored by WiFiManager; app settings
are stored in NVS Preferences.

For network/parser diagnosis, the URL field also accepts one direct
`https://lh3.googleusercontent.com/...` image URL. Direct mode skips album-page
parsing and repeatedly displays that image; it is not a multi-photo album.

The portal expires after five minutes. On timeout the device sleeps with only
Boot/Key enabled: neither PCF85063 nor ESP periodic wake is armed.

Stage 3 uses the original shared-album workflow on the station setup that
passed `nettest`: 802.11b/g/n HT20, modem sleep off, and DNS `8.8.8.8` /
`1.1.1.1`. Album retrieval uses a reused `WiFiClientSecure` with Google's GTS
Root R1 and an `HTTPClient` GET of the share
link, `Location` redirect follow, then `stream->find("id=\"_ij\"")` and
`stream->find("\",[\"https://lh3.googleusercontent.com/")` to collect photo
IDs. Images are requested as
`https://lh3.googleusercontent.com/<id>=w800-h480-c`. At most 100 IDs are
kept, and JPEG downloads are capped at 2 MB. A success screen reports the
number of parsed items and downloaded bytes. Stage 3 then sleeps with only
Boot/Key wake.

### 4. Image rendering

Flash `stage4` after Stage 3 succeeds. Google is asked for a server-cropped
800×480 JPEG. The decoder verifies those dimensions, applies the compiled-in
color LUT (`include/color_lut_data.h`: saturation, contrast, brightness, then
luma/RGB curves), then the captive-portal brightness/contrast/saturation,
then Yliluoma 2 + Blue Noise with GooDisplay measured Spectra 6 colors and
OKLab matching. That path matches OpenDithering's Waveshare PhotoPainter (E6)
preset: Spectra 6, GooDisplay calibration, Yliluoma 2 + Blue Noise, OKLab
(full). Local variance is an error-diffusion option and does not change this
ordered algorithm. The result maps to black/white/yellow/red/blue/green,
and writes the packed four-bit framebuffer directly in PSRAM. Install a LUT
from `python -m tools.color_tuner` (see `tools/README.md`). Stage 4 sleeps
with button wake only after displaying one photo.

### 5. Release

Flash `release`. Normal cold, Key, RTC, and timer wakes retrieve a random photo.
Boot always opens configuration. The last selected index is stored to avoid an
immediate repeat when multiple URLs are available.

After a successful refresh, NTP updates the PCF85063 and the configured
periodic wake is armed. With the default build flags, PCF85063 is primary and
the ESP RTC timer is a delayed backup. Network/photo errors use a 15-minute
retry. Configuration timeout never schedules a periodic retry.

The RTC is stored and logged in UTC; relative refresh intervals are unaffected
by the local timezone. Alarm setup reads the registers back and verifies that
GPIO6 returned high before deep sleep. Failure automatically leaves the ESP
timer as the wake source.

## Wake build switches

The defaults are in `include/board_config.h` and can be overridden by
PlatformIO build flags:

```ini
-D WAKE_PRIMARY_PCF85063=1
-D WAKE_ENABLE_ESP_TIMER_BACKUP=1
```

Set the first to `0` for ESP-timer-only operation. Set the second to `0` for a
strict PCF-only hardware test. The named Stage 2 environments already provide
the useful combinations.

## Resource and reliability limits

- Packed panel framebuffer: 192,000 bytes in PSRAM.
- JPEG input: 2 MB maximum in PSRAM.
- Album HTML: 2 MB parse limit, 100 unique URLs maximum.
- E-paper busy timeout: 45 seconds.
- HTTP connect/read timeout: 60 seconds.
- Portal timeout: 5 minutes.

Public Google page parsing is the least stable part of the product. Serial and
e-paper error messages distinguish Wi-Fi, album parsing, download, JPEG, and
panel failures.
