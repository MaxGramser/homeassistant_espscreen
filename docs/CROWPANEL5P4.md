# Elecrow CrowPanel Advanced 5 inch, ESP32-P4, experimental

This is the **Elecrow CrowPanel Advanced 5-inch ESP32-P4 HMI AI display** (SKU DHE04005D): a 5-inch 800 x 480 IPS panel
on a parallel RGB bus, GT911 capacitive touch, an ESP32-P4 with 16 MB flash and 32 MB PSRAM, an ESP32-C6 beside it for
Wi-Fi, speaker outputs and a PDM microphone.

It is the first ESP32-P4 board here with an RGB panel instead of a MIPI-DSI one. It shares its name with the larger
CrowPanel Advanced P4 boards, but not their hardware: the panel, the Wi-Fi pins and the way the backlight is driven all
differ, so the [10.1-inch board's](CROWPANEL101.md) firmware does not fit it. The CrowPanel Advance 5-inch with an
ESP32-S3 is another board again.

## Install

Choose **CrowPanel · 5 inch, Advanced 5 ESP32-P4** (marked Experimental) in **New screen** and follow
[Easy setup](EASY_SETUP.md). Keep an existing working profile if the board is already installed.

Tessera reads the chip's revision when it installs a screen and builds for what it finds
([CHIP_REVISIONS.md](CHIP_REVISIONS.md)). The board this was tried on has v1.3 silicon.

## Layout and capabilities

- 800 x 480 at 187 dpi, the standard look. A screen starts with three columns of three lying down and one of five
  standing up; the editor's Grid button gives it another.
- The backlight takes levels, through the board's STC8 helper chip: brightness is a percentage, and standby, night mode,
  Sleep and Wake are enabled. The BOOT key is the standby key.
- Pictures (album covers, the music library, camera stills) use the P4's own decoder. Live camera pictures are not drawn
  past LVGL: that path expects a MIPI-DSI panel on a P4 (`components/smart_display/engine_build.py`).
- The speaker outputs and the microphone are the screen's audio. The amplifiers have no volume register, so the volume is
  turned down in software.
- The SD card, the battery reading, the camera port, the radio socket and the UARTs are not configured.

## Hardware references

- [Elecrow's repository for this board](https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen),
  with its schematics (V1.0 and V1.1), hardware notes and ESPHome example.
- The panel uses ESPHome's `mipi_rgb` with `model: RPI` and the timings of Elecrow's ESPHome example (16 MHz). Tessera
  makes its bounce buffers forty lines instead of ten (`components/smart_display/glass_rgb_p4.cpp`).
- The pins:
  - Wi-Fi: ESP32-C6 over four-bit SDIO, reset GPIO20, CMD GPIO54, CLK GPIO53, D0 to D3 on GPIO52 to GPIO49. Elecrow's
    ESPHome example names GPIO32 for the reset, the larger boards' pin; the schematic has GPIO20.
  - I2C: SDA GPIO45, SCL GPIO46, for the GT911 (reset GPIO36, interrupt GPIO42) and the STC8 at address 0x2F.
  - STC8 registers: 0x1B backlight power, 0x20 backlight duty from 0 to 100, 0x1A amplifier enable (0 is on).
  - Panel: DE GPIO2, PCLK GPIO3, HSYNC GPIO40, VSYNC GPIO41, red GPIO19 to GPIO15, green GPIO14 to GPIO9, blue GPIO8 to
    GPIO4.
  - Speaker: I2S LRCLK GPIO21, BCLK GPIO22, data GPIO23. Microphone: PDM, clock GPIO24, data GPIO25.
    Both, and the amplifier enable, are in `packages/hardware/crowpanel5p4-audio.yaml`.

## What has been tried

On one board with v1.3 silicon, with a two-page music layout: installing over the air, Wi-Fi, taps and swipes, buttons that
play music, a speaker's volume, the music library with its covers, dimming, the BOOT key as the standby key and the wake by
touch.

With ESPHome's ten-line bounce buffers the picture had short horizontal lines of old rows all over; with forty lines they
were gone.

Not checked yet: the picture standing up, the board's own speaker and microphone, live camera pictures, and a run of days
with a full layout. On an RGB panel, also watch for a picture that shifts sideways while covers load.
