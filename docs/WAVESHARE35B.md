# Waveshare ESP32-S3-Touch-LCD-3.5B, 480 × 320

This is the **ESP32-S3-Touch-LCD-3.5B**: a 3.5-inch 320 x 480 panel with an **AXS15231B** controller on a
four-line QSPI bus (ESPHome's `mipi_spi` model `WAVESHARE-ESP32-S3-TOUCH-LCD-3.5B` carries the panel's init
sequence, chip select GPIO12 and 40 MHz data rate) and the controller's own **AXS15231B touch** half on I2C at
0x3B. The same controller as the [Guition JC3248W535](JC3248W535.md), a different board: four data lines
(GPIO1–4), clock GPIO5, I2C on GPIO8/7, backlight PWM on GPIO6 and the BOOT key on GPIO0 as the standby key.
16 MB flash, 8 MB octal PSRAM. The panel's native orientation is 320 x 480 portrait; the board file runs it
landscape (480 x 320) via a 90° rotation.

Not to be confused with the [Waveshare 3.5](WAVESHARE35.md) (ESP32-S3-Touch-LCD-3.5): that one is an ST7796
on a single SPI bus with an FT6336 touch; this one is the **-3.5B** — AXS15231B on QSPI, no separate touch chip.

## Install

Update Tessera Screen Manager and choose **Waveshare · ESP32-S3-Touch-LCD-3.5B** in **New screen**.
Follow [Easy setup](EASY_SETUP.md) to create a profile with its own name, Wi-Fi references and unique
API/OTA keys, then flash over USB the first time (the board is an ESP32-S3 on its own USB-Serial/JTAG port,
so esptool and ESPHome Web both see it; a fresh profile's keys are only on the board after that first USB
flash — an OTA from the new profile is refused until then).

The remote package is `packages/waveshare35b.yaml`; the checkout entry is `checkout/waveshare35b.yaml`. Both
combine `packages/core.yaml` with `packages/boards/waveshare-esp32s3-35b.yaml`.

## A full-screen panel: the partial windows do not land

The panel only takes a **full-screen write**. On the glass, with the usual small LVGL draw buffer, only the
first band the size of the buffer shows — 40 rows of the canvas with a 12% buffer — and the rest of the screen
stays at its power-on noise; once the UI redraws in areas (sending a layout, a clock tick), the small
CASET/RASET windows a driver writes a patch into do not land and the picture doubles up over itself.

So this board is the one that renders the whole canvas every frame (`LVGL_BUFFER_SIZE: "100%"` and
`LVGL_FULL_REFRESH: "true"` in its board file; `LVGL_FULL_REFRESH` is a substitution of `packages/core.yaml`,
false on every other board). One full-screen flush per frame is the write that does work. It costs about
300 ms per LVGL operation on the glass (the firmware's own log: `lvgl took a long time for an operation
(300 ms)`), which is fine for a clock, tiles and page switches, and is the price of the panel taking no
partial window.

The reset line is on the board's TCA9554 expander (EXIO1) but ESPHome's model sends no reset and the panel
works without one: a `pca9554` block and a `reset_pin` were tried and made no difference, so the board file
has neither.

## Layout and capabilities

- Landscape: 480 x 320, two columns of two cells. Portrait: 320 x 480, one column of three cells.
- Standard look at 165 dpi.
- No camera package: camera tiles and snapshots are not included.
- Touch: the AXS15231B's touch half reports pixel coordinates; the touch transform needs none of
  `packages/core.yaml`'s `false` defaults changed on the bench unit.
- The backlight is a PWM pin (GPIO6, 20 kHz): dimming, standby, night mode and the alert's flashes work as on
  the other lit boards.
- Standby key: the BOOT key (GPIO0); the PWR key reaches the chip only through the board's AXP2101 PMU.

## Not yet tried on this glass

The board is `experimental`: the picture, the colour order and the rotation were seen on one 3.5B, but the
touch corners, the drag and the page switch, and the board standing up, have not been walked through yet
(docs/ADDING_A_BOARD.md, "Then the board itself").
