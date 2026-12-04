# Waveshare ESP32-S3-Touch-LCD-2.8B, experimental

This is the **ESP32-S3-Touch-LCD-2.8B**: a 2.8-inch 480 x 640 IPS panel with an ST7701S driver over RGB, GT911
capacitive touch, a TCA9554 IO expander, 8 MB octal PSRAM and 16 MB flash. Tried on one board: the picture, the colours
(gradients and greys checked against a test page of single bits) and touch. Not yet through the project's own acceptance.

## Install

Update Tessera Screen Manager and choose **Waveshare · 2.8 inch** (ESP32-S3-Touch-LCD-2.8B, marked Experimental) in
**New screen**. Follow [Easy setup](EASY_SETUP.md) to create a profile with its own name, Wi-Fi references and unique
API/OTA keys. Keep an existing working profile if the board is already installed.

The remote package is `packages/waveshare28b.yaml`; the checkout entry is `checkout/waveshare28b.yaml`.
Both combine `packages/core.yaml` with `packages/boards/waveshare28b.yaml`, which includes the hardware in
`packages/hardware/waveshare-esp32s3-28b.yaml`. The board has one USB-C port, on the chip's own USB, so the log goes
out over `USB_SERIAL_JTAG`.

The board needs ESPHome 2026.11.0 or newer (`min_version` in its hardware file), because its display driver is a copy of
that version's `mipi_rgb` (below).

## The display driver: no COLMOD

The display is `platform: mipi_rgb_ws28b`, ESPHome's `mipi_rgb` in `components/mipi_rgb_ws28b/` with one more option,
`send_colmod`. ESPHome always appends COLMOD (0x3A) after a board's init sequence, 0x55 for `16bit` and 0x66 for `18bit`.
With either value this panel reads the RGB lines shifted: the top bits of every channel stay dark, gradients repeat and
greys turn green or purple, whatever order the data pins are given in. Waveshare's own Arduino example for the board
never sends 0x3A and the panel keeps its power-on format; with `send_colmod: false` this board does the same, and the
test page shows smooth gradients and neutral greys with Waveshare's pin order. `components/mipi_rgb_ws28b/README.md`
has the details. If ESPHome gets a way to leave COLMOD out, the board goes back to `platform: mipi_rgb` and the folder
goes away.

## Layout and capabilities

- The glass is as large as the CYD's 2.8 inches at twice the density (285.7 dpi), so it takes the CYD's compact look
  and grid: two columns of three cells lying down, one column of four standing up. With the standard look a light's
  full view ran past the bottom of the glass. Lying down is `ROTATION_LANDSCAPE: 90`.
- The backlight is a PWM pin of the chip (GPIO6, 20 kHz as in Waveshare's example), so brightness, standby, night mode
  and the alert's flashes work as on the other PWM boards.
- No camera pictures (`features/camera.yaml` is left out, as on the 3.5-inch Waveshare): lying down the glass is about
  42 mm high, too low for the alert card to hold a picture next to its words. `ui_snapshot` works (`features/snapshot.yaml`).
- GT911 reports pixel coordinates, with no calibration.
- The battery charger, the buzzer, the motion sensor (QMI8658), the clock chip (PCF85063) and the SD card stay unused.

## Hardware references

- [Waveshare wiki](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-2.8B) and its Arduino example.
- Community ESPHome configuration:
  [bundoon/Waveshare-ESP32-S3Touch-LCD-2.8B-Display-Working-with-ESPHome](https://github.com/bundoon/Waveshare-ESP32-S3Touch-LCD-2.8B-Display-Working-with-ESPHome).
- I2C: SDA GPIO15, SCL GPIO7, shared by the GT911 (0x5D), the TCA9554 (0x20) and the other chips.
- TCA9554: EXIO0 resets the panel, EXIO1 resets the touch panel, EXIO2 selects the panel for its setup.
- The ST7701S takes its setup over three-wire SPI on chip pins: clock GPIO2, data GPIO1 (shared with the SD card).
- RGB: DE GPIO40, PCLK GPIO41, HSYNC GPIO38, VSYNC GPIO39, 16 MHz pixel clock (Waveshare's example runs 30 MHz).
- Touch interrupt: GPIO16. Backlight: GPIO6.

## What to report while testing

Report through **My screen works** or a GitHub issue: colours and greys, touch at the edges, the backlight at its
dimmest and from standby, both orientations, and `sensor.<screen>_heap_free` after the first boot with a full layout.
