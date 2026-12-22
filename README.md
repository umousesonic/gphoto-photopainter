# Google Photos for Waveshare PhotoPainter

Turn a Waveshare ESP32-S3 PhotoPainter into a Wi-Fi photo frame. It picks a
random photo from a Google Photos album, shows it on the 7.3-inch six-color
e-paper display, and sleeps until the next update. 

* [Flash the firmware](#1-build-and-flash)
* [Set up the frame](#2-connect-wi-fi-and-add-an-album)
* [Daily use](#daily-use) 
* [Troubleshooting](#troubleshooting)
* [Color presets](#create-and-install-a-color-preset)
* [Build targets](#build-targets)
* [Resources and Thanks](#resources-and-thanks)
* [License](#license)

## 1. Build and flash

You need the Waveshare **ESP32-S3 PhotoPainter** (800 × 480 display, 16 MB
flash, 8 MB PSRAM), a USB-C data cable, and a computer with internet access.
A charge-only cable will not work for flashing.

1. Install [Visual Studio Code](https://code.visualstudio.com/Download).
2. In VS Code, open **Extensions**, search for **PlatformIO IDE**, and
   install the extension published by PlatformIO. Wait for setup to finish.
3. On this repository's GitHub page, click **Code → Download ZIP** and
   extract it. In VS Code, select **File → Open Folder** and open the
   extracted folder containing `platformio.ini`.
4. Connect the frame by USB and turn it on with **PWR** if needed.
5. In VS Code, open the **PlatformIO** sidebar, then go to **Project Tasks →
   release → General → Upload**. **Upload** builds the firmware and flashes
   it to the board. To compile without flashing, choose **Build** in the
   same menu. The first build may take a few minutes to download tools.
6. Wait for `SUCCESS`. On a fresh setup, the frame should show
   `CONFIGURATION REQUIRED` after it restarts. If it already has saved
   settings, it can reuse them.

Use **`release`** for everyday use. The project default, `stage3`, only
checks album and image downloads.

If you prefer the terminal, open **PlatformIO: New Terminal** from the VS Code
Command Palette. Run `pio run -e release` to build or
`pio run -e release -t upload` to build and flash.

## 2. Connect Wi-Fi and add an album

1. In Google Photos, open the album and choose **Share → Create link**.
   Copy the link. Open it in a private browser window to make sure it works
   without signing in. **Anyone with the link can view the album**; only use
   photos you're comfortable sharing this way.
2. On your phone or computer, join the `PhotoPainter-XXXX` Wi-Fi network
   shown on the frame. The password is `paintphotos`. Stay connected if your
   device says this network has no internet.
3. Open `http://192.168.4.1` and select **Configure WiFi**. Choose your
   **2.4 GHz** network and enter its password.
4. Paste the `https://photos.app.goo.gl/...` or
   `https://photos.google.com/share/...` album link. Set the refresh interval
   in seconds: `3600` for one hour, `21600` for six hours (the default), or
   `86400` for one day. The allowed range is 60 seconds to 27 days.
5. Leave brightness, contrast, and saturation at `100` to start
   (each accepts `0`–`200`). Click **Save** and wait for the first photo.

The setup network closes after five minutes. If it times out, use the BOOT
reset below to reopen setup.

## Daily use

- **Automatic refresh:** Leave the frame powered. It gets a random photo at
  each update and avoids immediately repeating the last one when it has
  multiple photos to choose from. E-paper keeps showing the image during
  deep sleep. The `release` build normally retries Wi-Fi or photo errors
  after 15 minutes.
- **KEY:** Press to wake the frame and request another photo. Keep the frame
  within range of your Wi-Fi so it can reconnect when it wakes.
- **BOOT (short press):** Show the status bar with UTC time, Wi-Fi status,
  photo number, and battery level.
- **BOOT (hold):** To change Wi-Fi, the album, or display settings, hold BOOT.
  If the frame is asleep, keep holding for at least five seconds **after the
  status bar appears**, then release. This clears the saved Wi-Fi and frame
  settings and reopens setup. A normal power cycle does not clear them.

Google Photos is accessed through the shared album's web page, not an
official album API. If Google changes that page, album loading may stop
working until the firmware is updated.

## Troubleshooting

- **The photo never changes and KEY does nothing:** E-paper keeps showing the
  last image even when the frame is off. If you're using a battery, check
  that its connector is seated and charge the frame from a known-good 5 V USB
  supply. If it still does not respond after charging overnight, briefly
  press **PWR** to turn on the board's power controller (PMIC). Look for the
  red **PWR** light when it turns on, then try **KEY** again. If it works on
  USB but shuts off when unplugged, recheck the battery and its connector.
- **KEY updates the photo, but automatic updates never happen:** Make sure
  you flashed `release` and check your refresh interval (six hours by
  default). `STAGE 3: RETRIEVAL OK` means you flashed the download test;
  upload `release` for scheduled updates.
- **Upload cannot find the board or stalls at `Connecting...`:** Close the
  serial monitor and try a USB data cable plugged directly into your
  computer. To enter download mode, hold **PWR** for five seconds to turn
  the frame off, then hold **BOOT** while pressing **PWR**. Release **BOOT**
  and retry **Upload**. The serial port may change in download mode.
- **The screen still says `Downloading` after upload:** Once PlatformIO has
  finished, release **BOOT** and tap **KEY**. If the screen does not change,
  turn the frame off and back on with **PWR**, without holding **BOOT**. If
  the upload failed, use the **BOOT** + **PWR** sequence above and retry.
  Leave the buttons alone while the upload is writing.
- **No setup Wi-Fi or the setup page won't open:** The setup network may
  have timed out, or the frame may already be configured. Use the
  [BOOT hold](#daily-use) to clear the settings and reopen setup. Join
  `PhotoPainter-XXXX` and stay on it despite the “no internet” warning.
  Enter `http://192.168.4.1` in your browser's address bar.
- **The frame won't join Wi-Fi or has no internet:** The ESP32-S3 uses
  **2.4 GHz** Wi-Fi with 802.11b/g/n enabled. Check the password and try
  a separate 2.4 GHz network with **WPA2-Personal** and **20 MHz** channel
  width if a combined-band mesh, Wi-Fi 6-only mode, or WPA3 is causing
  trouble. A 2.4 GHz phone hotspot is a quick comparison. Avoid guest
  networks that require a browser sign-in. If it joins but can't reach
  Google, check whether the network allows public DNS (`8.8.8.8` or
  `1.1.1.1`). Use `nettest` to check connectivity separately from the album.
- **Wi-Fi works, but the album fails:** Open the shared album link in a
  private browser window and confirm it shows photos without a sign-in.
  A direct `https://lh3.googleusercontent.com/...` image URL in setup can
  test the download without the album parser. If that works but the album
  doesn't, the issue may be the share link or Google's page format.
- **Serial logs show a TLS or certificate verification error:** Check for
  `NTP synchronization timed out`. The frame needs the correct time to
  validate certificates, so try a network that permits internet time
  sync and does not intercept HTTPS. If the error persists, rebuild and
  flash `release` from the latest source. The firmware ships with Google
  Trust Services roots and checks for updates after time sync; you don't
  install certificates on the frame manually. See the
  [Google CA repository](https://pki.goog/repository/) for the published roots.

For detailed logs, connect the frame by USB and press **KEY** to wake it.
When the serial port appears, open PlatformIO's monitor at `115200` baud
(`pio device monitor`).

## Create and install a color preset

The optional desktop color tuner lets you preview photos in the panel's six
colors and save your adjustments as a lookup table (LUT). The firmware uses
this preset for every photo.

1. Install [Python 3.10 or newer](https://www.python.org/downloads/). In
   VS Code, open **Terminal → New Terminal** in the project folder and run:

   ```sh
   python -m pip install -r tools/requirements.txt
   python -m tools.color_tuner
   ```

   If your computer uses `python3`, substitute it for `python`. On Linux,
   install your distribution's Tkinter package if the app reports that
   `tkinter` is missing.
2. Click **Open file…** to open a sample JPEG, or paste a public Google
   Photos link and click **Load**. Adjust brightness, contrast, saturation,
   and curves while checking the right-hand preview. Try a few photos
   before settling on a preset.
3. Click **Save preset…** and save an editable `.json` file or choose
   `.pplut` for a compact binary. To import an existing preset, click
   **Load preset…** and choose either format.
4. Click **Install into firmware**. This writes
   `include/color_lut_data.h` on your computer. Rebuild and upload
   **`release`** as described in [Build and flash](#1-build-and-flash) to
   apply the preset to the frame. The preset file itself is not copied to
   the frame.

To install a saved preset without opening the tuner, run
`python -m tools.color_tuner.embed "path/to/preset.pplut"` (or use a `.json`
file), then rebuild and upload `release`. The frame's setup portal applies
its brightness, contrast, and saturation after the LUT. Leave them at `100`
to see the preset without additional adjustments.

## Build targets

The targets are defined in [`platformio.ini`](platformio.ini). To flash a
different target, select its **Upload** task or replace `release` in
`pio run -e release -t upload`.

- `release` — Everyday firmware: displays photos and schedules the next
  update via the PCF85063 clock, with an ESP timer as backup.
- `stage1` — Display and PSRAM check. Shows `STAGE 1: DISPLAY OK` and
  stays awake.
- `stage2-esp` — Deep-sleep wake test using only the ESP timer for scheduled
  wakes.
- `stage2-pcf` — Deep-sleep wake test using only the PCF85063 clock alarm
  for scheduled wakes.
- `stage2-backup` — Deep-sleep wake test using the PCF85063 alarm with an
  ESP timer fallback. All three Stage 2 targets request a 30-second wake
  interval; the on-screen `5 SEC` label is stale.
- `stage3` (PlatformIO default) — Tests Wi-Fi setup, album loading, and
  JPEG download. Reports the result without displaying a photo.
- `stage4` — Downloads and displays one photo per run. After a successful
  update, it sleeps until a button press instead of scheduling another photo.
- `nettest` — Tests Wi-Fi, DNS, HTTP, and HTTPS separately from Google
  Photos. Look for `[nettest]` in the serial log.
- `partial` — Tests partial e-paper updates over color bars. **KEY** draws
  another overlay; **BOOT** restores the background.
- `counter` — Tests fast e-paper updates with a ticking counter. **KEY**
  steps the counter; **BOOT** compares it with a full-color refresh.

## Resources and Thanks

- Hardware: [Waveshare PhotoPainter wiki](https://www.waveshare.com/wiki/ESP32-S3-PhotoPainter)
  for the schematic and vendor documentation. Buy from the
  [Waveshare store](https://www.waveshare.com/esp32-s3-photopainter.htm) or
  [RobotShop](https://www.robotshop.com/products/waveshare-esp32-s3-photopainter-73-full-color-e-paper-photo-frame-800480-solid-wood-no-battery).
- Setup: [PlatformIO for VS Code](https://docs.platformio.org/en/latest/integration/ide/vscode.html)
  and [Google Photos sharing help](https://support.google.com/photos/answer/6131416?hl=en).
- HTTPS certificates: [Google Trust Services CA repository](https://pki.goog/repository/)
  and [Google's PEM root bundle](https://pki.goog/roots.pem). The firmware
  includes Google roots; you don't need to install certificates yourself.
- Advanced color tuning: [Color tuner reference](tools/README.md).

## License

Original project material is licensed under the source-available
[MIT + NO CLAUDE License (MITNC-1.0)](LICENSE). Third-party material and
dependencies retain their original licenses; see [third-party notices](THIRD_PARTY_NOTICES.md).
