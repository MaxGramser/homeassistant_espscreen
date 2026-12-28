# Waveshare ESP32-S3-Touch-AMOLED-1.64, 456 × 280

A 1.64-inch 280 × 456 AMOLED with a CO5300 controller over QSPI (ESPHome's `mipi_spi` model
`WAVESHARE-ESP32-S3-TOUCH-AMOLED-1.64`), **FT3168 capacitive touch** over I2C, a QMI8658 motion sensor and a
connector for a 3.7 V lithium cell, on an ESP32-S3R8 with 16 MB flash and 8 MB PSRAM.

The package is `packages/waveshare164.yaml`, the checkout entry `checkout/waveshare164.yaml`. Both combine
`packages/core.yaml` with `packages/boards/waveshare-esp32s3-164.yaml`.

## Two PCB versions

The chip select of the panel moved between the two versions of the board. The board file is set for **V1.1**
(`cs_pin: GPIO46`). Waveshare's documentation gives **GPIO9** for the first version. If the display of a V1 board
stays dark, set that in the screen's Override YAML (the first version has not been tried):

```yaml
display:
  - id: !extend my_display
    cs_pin:
      number: GPIO9
      ignore_strapping_warning: true
```

## Density

The glass is 22 × 36 mm, 326 dpi, smaller than any other board here. The looks size everything in millimetres, and at
326 dpi labels on the settings pages were cut to a few letters. The board file therefore states `DISPLAY_DPI: "230"`.
The size in inches the app works out from it (2.3) is larger than the glass really is (1.64).

## What the board has

- Landscape: 456 × 280, one cell. Portrait: 280 × 456, two cells under each other.
- The compact look.
- Brightness goes to the panel as a command; there is no backlight.
- Standby comes after 1 minute and is dark, by day and at night (standby and night brightness 0 %), because an AMOLED
  wears where it stays lit. A screen that already stored settings keeps its own.
- **BOOT** toggles standby. The second key is **RST** and restarts the chip.
- **Wake when moved** is on at first. After a standby by hand it waits for 60 seconds without movement.
- Battery: the voltage on GPIO4 behind a 1:3 divider. Without a cell the level means nothing. Charging is not detected.
- Not included: camera pictures, snapshots. The TF card slot is unused.

## Tried on the glass

On one V1.1 board, with a screen's own profile built from app 0.4.124 (ESPHome 2026.11.1):

- picture, touch, brightness, standby with BOOT
- Wake when moved after the standby time ran out
- both battery sensors appear in Home Assistant, without a cell connected

Not tried: a V1 board, a connected cell, Wake when moved after a standby by hand, and the screen lying down.
That profile had the same hardware sections and features as this board file, except `features/large-icons.yaml`.
