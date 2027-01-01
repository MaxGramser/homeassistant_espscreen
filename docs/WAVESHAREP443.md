# Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3, experimental

This is the **ESP32-P4-WIFI6-Touch-LCD-4.3** from Waveshare: a 4.3-inch 480 x 800 panel with an ST7701 MIPI-DSI driver
and GT911 capacitive touch, an ESP32-P4 with 32 MB flash and 32 MB PSRAM, an ESP32-C6 beside it for Wi-Fi, and a speaker
(ES8311) and two microphones (ES7210). Tessera runs it lying down at 800 x 480, a quarter turn of the panel.

It is not the ESP32-S3-Touch-LCD-4.3 or [4.3C](WAVESHARE43C.md), which have another chip, and not the
[Guition JC4880P443](JC4880P443.md), which has glass of the same size but is wired otherwise.

Community members ran it on their boards (see "Who tried what" below). The project has not tried it on one, so the
board is **experimental**.

## Which silicon

Waveshare's ESP32-P4 boards come with two revisions of the chip, and firmware for one does not start on the other.
Tessera reads the chip when it installs a screen over USB and builds for the revision it finds
([CHIP_REVISIONS.md](CHIP_REVISIONS.md)), so install the first time over USB.

A build of your own, from a checkout or in ESPHome Device Builder, has nobody to read the chip. Without a revision it
builds for the earlier silicon, and on a v3.x chip that firmware restarts again and again straight after the bootloader.
State what the USB log says, `302` for v3.2:

```yaml
substitutions:
  CHIP_REVISION: "302"
```

## Install

Update Tessera Screen Manager and choose **Waveshare · 4.3 inch, ESP32-P4-WIFI6-Touch-LCD-4.3** (marked Experimental) in
**New screen**. Follow [Easy setup](EASY_SETUP.md) to create a profile with its own name, Wi-Fi references and unique
API/OTA keys. Keep an existing working profile if the board is already installed.

The remote package is `packages/wavesharep443.yaml` and the checkout entry `checkout/wavesharep443.yaml`. Both combine
`packages/core.yaml` with the board file `packages/boards/wavesharep443.yaml`.

A board that finds no Wi-Fi network at all may need newer firmware on its ESP32-C6: one unit did, and connected after
ESPHome's ESP32 Hosted update (GitHub #329).

## Layout and capabilities

- 800 x 480 at 217 dpi, the standard look, three columns of three cells lying down and one column of four standing up.
- The backlight dims, and standby, night mode, Sleep, Wake and the alert's flashes are enabled. See "Backlight" below.
- The touch panel reports pixels, with no calibration.
- Camera tiles, full-screen snapshots and the live camera of the P4 boards, camera alerts and media artwork use the
  shared PSRAM implementation. The board's own camera connector is not configured.
- The speaker and the two microphones are wired as on the [Waveshare ESP32-P4 86 panel](WAVESHAREP4.md), and the board
  takes its audio, experimental: a media player in Home Assistant, and the microphone settings and echo cancellation
  under Screen settings. [P4_AUDIO.md](P4_AUDIO.md) says how the echo cancellation works.
- The BOOT key puts the screen in standby and wakes it.
- The microSD slot is not configured.

## Backlight

The AP3032 that drives the backlight has two lines from the chip. GPIO26 dims: its PWM, smoothed by a filter, shifts the
LED current. It cannot be trusted to reach zero, so on some units the glass kept glowing in standby. GPIO33 is the
driver's own switch, and brightness 0 and standby use that.

Where the light goes out at the low end differs from unit to unit. The lowest lit level is 5 %. If yours is dark at a low
brightness, raise it in the screen's Override YAML:

```yaml
substitutions:
  BACKLIGHT_MIN_POWER: "0.10"
```

## Who tried what

- [@whistlevisor](https://github.com/whistlevisor) made the board file this one comes from (GitHub #536) and ran it on a
  board with chip revision v3.2: the display and the touch, a radio stream and a call over the speaker and the
  microphones, the BOOT key, and a night without a restart.
- [@tuct](https://github.com/tuct) ran it on a second board, also v3.2, found in the schematic how the backlight works and
  made the backlight as it is here: no flicker or whine from 5 to 100 %, and dark in standby. @whistlevisor confirmed it.
- [@alex-rs](https://github.com/alex-rs) made a board file of their own (GitHub #329) and ran it on a board with chip
  revision v1.3: it started, and touch, audio and Wi-Fi came up without errors. The picture was not checked there.
- [@txmiker](https://tessera-maxgramser.on-forge.com/wishlist/151) asked for the board and gave a working configuration.

This board file has the same pins and panel, in the parts the other boards use now. It builds and draws in Tessera's own
render; nobody has run this exact file on the glass yet.

## Hardware references

- [Waveshare's product page](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-4.3.htm) and its
  [board support package](https://components.espressif.com/components/waveshare/esp32_p4_wifi6_touch_lcd_4_3).
- The display is ESPHome's `model: JC4880P443` with the reset on GPIO27. Waveshare's package has an init table of its own,
  with other gamma and power values, which #329 wrote out as a `CUSTOM` model: the place to look if a board stays black
  while its backlight and touch work.
- The pins:
  - Wi-Fi: ESP32-C6 over four-bit SDIO, reset GPIO54, clock GPIO18, command GPIO19, data GPIO14 to GPIO17.
  - I2C: SDA GPIO7, SCL GPIO8, for the touch panel and the audio codecs. The touch has no reset or interrupt line.
  - Backlight: GPIO26, inverted PWM at 20 kHz, and GPIO33, the driver's switch.
  - Audio: I2S MCLK GPIO13, BCLK GPIO12, LRCLK GPIO10, speaker data GPIO9, microphone data GPIO11; amplifier GPIO53.
  - The BOOT key: GPIO35.

## What to report while testing

1. The silicon revision from the first lines of the USB log, a successful boot and appearance in Tessera.
2. Correct colours and a stable picture, lying down and standing up, also on a board with chip revision v1.3.
3. Taps near each corner, slider drags and edge swipes.
4. The lowest brightness: whether the glass is still lit, and the `BACKLIGHT_MIN_POWER` your unit needed.
5. Echo cancellation during a call, on and off.
6. `sensor.<screen>_heap_free` with a full layout, and how long the screen stayed running.

Do not publish Wi-Fi passwords or API/OTA keys with logs.
