# Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3, experimental

This is the **ESP32-P4-WIFI6-Touch-LCD-4.3** from Waveshare: a 4.3-inch 480 x 800 IPS panel with MIPI-DSI and GT911
capacitive touch, an ESP32-P4 with 32 MB of flash and 32 MB of PSRAM, an ESP32-C6 beside it for Wi-Fi, a speaker (ES8311)
and two microphones (ES7210), a MIPI-CSI camera port and a microSD slot. It is not the
[ESP32-S3-Touch-LCD-4.3](WAVESHARE43C.md) family, and not the 4-inch [ESP32-P4-86-Panel](WAVESHAREP4.md), although it
shares that board's main-board wiring.

It has run on two real boards, both with silicon revision v3.2: the display, the touch, the speaker and the microphones
(a media player and a call) and the BOOT key as the standby key work, and the backlight dims at 20 kHz without flicker
and goes fully dark in standby. Echo cancellation on its own, a long run with a full layout and the Wi-Fi link at 40 MHz
have not been checked yet (see "What to report while testing" below), so the board is **experimental**.

## Install

Update Tessera Screen Manager and choose **Waveshare · 4.3 inch, ESP32-P4-WIFI6-Touch-LCD-4.3** (marked Experimental) in
**New screen**. Follow [Easy setup](EASY_SETUP.md) to create a profile with its own name, Wi-Fi references and unique
API/OTA keys. Install over USB the first time, so that Tessera can read the chip and build for its revision. Keep an
existing working profile if the board is already installed.

The remote package is `packages/wavesharep443.yaml` and the checkout entry `checkout/wavesharep443.yaml`. Each combines
`packages/core.yaml` with the board file `packages/boards/wavesharep443.yaml`.

## Which silicon

Waveshare's ESP32-P4 boards come with two revisions of the chip, and firmware for one does not start on the other
([CHIP_REVISIONS.md](CHIP_REVISIONS.md)). The board file states no revision: Tessera reads the chip when it installs a
screen and builds for the revision it finds. A firmware built for the wrong revision resets again and again straight
after the ROM's `entry` line, before the bootloader prints anything. The board this file was tried on carries v3.2.

## Hardware

| Part | Configuration |
| --- | --- |
| Processor | ESP32-P4, 360 MHz (`packages/hardware/esp32p4-c6.yaml`, shared with the Guition P4 panels and the Waveshare P4 86 panel) |
| Memory | 32 MB flash, 32 MB PSRAM |
| Display | 480 x 800 ST7701 behind MIPI-DSI, ESPHome's `JC4880P443` model with the reset on GPIO27 |
| Backlight | AP3032 driver: dimmed by an inverted 20 kHz PWM on GPIO26 (filtered into its feedback), switched off by BL_EN on GPIO33 |
| Touch | GT911, SDA GPIO7, SCL GPIO8, no reset or interrupt line wired, polled every 20 ms |
| Wi-Fi | ESP32-C6 over SDIO (reset GPIO54, clock GPIO18, command GPIO19, data GPIO14-17) |
| Audio | ES8311 speaker and ES7210 microphones on the touch bus, I2S on GPIO13, GPIO12, GPIO10, GPIO9 and GPIO11, amplifier enable GPIO53 (`hardware/wavesharep4-audio.yaml`) |
| Standby key | The BOOT key, GPIO35 |
| Not configured | The microSD slot, the camera port's sensor and the 40-pin header |

The pins come from Waveshare's board package in Espressif's component registry
([waveshare/esp32_p4_wifi6_touch_lcd_4_3](https://components.espressif.com/components/waveshare/esp32_p4_wifi6_touch_lcd_4_3))
and from what the board ran.

The display uses the ST7701 sequence and timings that ESPHome ships for the Guition JC4880P443, a panel of the same size and
controller, and the picture is drawn correctly. If another batch of this board stays black while its backlight and touch
work, the panel needs its own `model: CUSTOM` table; please open an issue with the USB log.

## Layout and capabilities

- The glass has the size and resolution of the Waveshare 4.3-inch, 800 x 480 at 217 dpi, so it takes the same grid:
  three columns of three lying down, one column of four standing up.
- The panel is 480 x 800 itself. Lying down is a quarter turn, standing up a half turn.
- The backlight dims: brightness is a percentage, and standby, night mode, Sleep, Wake and the alert's flashes are
  enabled. Waveshare dims it as the AP3032 datasheet's "filtered PWM" circuit: GPIO26's PWM, smoothed by 10 kOhm and
  100 nF, shifts the driver's feedback, so the LED current follows the PWM about linearly. Where it reaches zero differs
  from unit to unit: one unit still glowed with the pin held high, another went dark below 30 %. So brightness 0 and
  standby switch the driver itself off with BL_EN (GPIO33), and the lowest lit level is `BACKLIGHT_MIN_POWER` (5 % of
  the current); raise it in a screen's own YAML if the low levels of a unit stay dark. The PWM runs at
  `BACKLIGHT_FREQUENCY`, 20 kHz, far above the filter's corner and above hearing; at ESPHome's default of 1 kHz the
  dimming voltage ripples by about 0.8 V.
- The GT911 reports pixel coordinates, with no calibration.
- Camera tiles, full-screen snapshots and media artwork use the shared PSRAM implementation. The camera port's own sensor
  is not driven: Waveshare sells an OV5647 for it, and the screen camera plugin drives a different one.
- The speaker and the microphones are wired as on the Waveshare P4 86 panel, and so the board takes its audio unchanged: a media player
  in Home Assistant, Volume and Microphone under Screen settings, and echo cancellation on the AEC transport. A radio
  on the media player and a call both worked; see [P4_AUDIO.md](P4_AUDIO.md) for the transports.

## What to report while testing

Open an issue with the USB log and say which of these you ran:

- echo cancellation, with and without it, during a call;
- the lowest brightness: whether it is still lit, and the `BACKLIGHT_MIN_POWER` your unit needed;
- a full layout for a few hours: `sensor.<screen>_heap_free` under 40 KB is too little (docs/ADDING_A_BOARD.md);
- another batch of the board, with its chip revision.
