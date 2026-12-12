# Waveshare ESP32-S3-Touch-LCD-4, revision 3.0, experimental

This is revision 3.0 of the **ESP32-S3-Touch-LCD-4**, the plain board without the "B": a 4-inch 480 x 480 IPS panel
with an ST7701S driver over RGB, GT911 capacitive touch, and a **TCA9554** I/O expander. Its backlight is a single
line on that expander: the glass is lit or dark, and the brightness cannot be changed.

It is **not** the same board as either of these two, which look similar but use other pins:
- [WAVESHARE4B.md](WAVESHARE4B.md) - the "4B" board (I2C on GPIO47/48, other pins).
- [WAVESHARE4V4.md](WAVESHARE4V4.md) - revision 4.0 of this same board name, which has Waveshare's CH32V003
  expander at address 0x24 instead of a TCA9554 at 0x20.

Picking the wrong one of the three is the likeliest mistake. A V4.0 screen built on a Rev3.0 board shows a picture, but
the log says `waveshare_io_ch32v003 is marked FAILED`, and the touch answers only now and then: its reset and
interrupt lines are on the expander, which is not there. If the I2C scan in the boot log finds `0x20` and not `0x24`,
this is the board.

## Install

Update Tessera Screen Manager and choose **Waveshare · 4 inch Rev3.0** (ESP32-S3-Touch-LCD-4 Rev3.0, marked
Experimental) in **New screen**. Flash it over USB the first time, then update it over Wi-Fi.

Keep a USB cable ready for a recovery reflash.

## What is known

Seen on one board (December 2026): the picture, the touch on every tile, the backlight on and off, standby (the
screensaver) and the wake by touch, the rotation, and cold starts from unplugged power. The board does not start by
itself when power returns: its power button has to be pressed (as seen on the board that was tried; the schematic
has a battery and power chip, SW6106, with a key input). After that the backlight and the touch came up every time.

The touch needs the GT911's interrupt line (GPIO16) as well as its reset (EXIO0): without the interrupt line the
chip's I2C address is not set at its reset, and a release can arrive a second or two late, so taps become long
presses.

| Area | Source |
|---|---|
| I2C bus (SDA GPIO15, SCL GPIO7) | Waveshare's V3.0 example repository and vincentmakes/ComfoSense-Touch |
| TCA9554 at 0x20: EXIO0 touch reset, EXIO1 backlight enable, EXIO2 LCD reset | the same two sources |
| GT911 interrupt on GPIO16 | the same two sources; needed for a reliable touch |
| RGB data bus, init-SPI pins (CLK GPIO2, MOSI GPIO1, CS GPIO42), porches and pulse widths | Waveshare's `01_HelloWorld.ino` (V3.0 branch); the picture is right on the board that was tried |
| ST7701S init sequence | ESPHome's `mipi_rgb` `ST7701S` model |
| Pixel clock (16 MHz), `pclk_inverted`, `color_order`, `invert_colors` | copied from the 4B board; the picture is right |
| Flash size, UART | copied from the 4B board, not checked against this board |

## Not tried yet

The camera and the self test. Nobody has confirmed that the board's RAM is
enough for a full layout: read `sensor.<screen>_heap_free` after the first boot with one (docs/ADDING_A_BOARD.md says under 40 KB is too little).

## What to report while testing

1. Board revision: "Rev 3.0" printed on it, and `0x20` in the I2C scan of the boot log (USB).
2. Does the backlight come on at every start, also from a cold start?
3. Does touch land where you tap, and does a tap always count as a tap?
4. After a power loss, does the board start by itself, or only after the power button? Then: do the backlight and the touch come up every time?
5. Any reset, brownout or I2C error in the log, especially right after power-on.

Do not publish Wi-Fi passwords or API/OTA keys with logs.

## Hardware references

- [waveshareteam/ESP32-S3-Touch-LCD-4, branch V3.0](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-4/tree/V3.0) -
  Waveshare's example repository for this board and revision.
- [vincentmakes/ComfoSense-Touch](https://github.com/vincentmakes/ComfoSense-Touch) - a community firmware that
  tells revision 3 (TCA9554) from revision 4 (CH32V003); its `src/board_config.h` confirms the I2C bus, the expander
  address and the GT911 pin.
- [ESPHome MIPI RGB](https://esphome.io/components/display/mipi_rgb/), `model: ST7701S`.
