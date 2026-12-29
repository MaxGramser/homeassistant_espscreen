# Waveshare ESP32-S3-Touch-AMOLED-1.75, 466 x 466

A round 1.75-inch 466 x 466 AMOLED with a CO5300 controller over QSPI
(ESPHome's `mipi_spi` model `WAVESHARE-ESP32-S3-TOUCH-AMOLED-1.75`),
**CST9217 capacitive touch** over I2C, a QMI8658 motion sensor and a
connector for a 3.7 V lithium cell, on an ESP32-S3R8 with 16 MB flash and
8 MB PSRAM.

The package is `packages/waveshare175.yaml`, the checkout entry
`checkout/waveshare175.yaml`. Both combine `packages/core.yaml` with
`packages/boards/waveshare-esp32s3-175.yaml`.

The circular frame is adapted from kegelmeier's experimental round layout
for the LILYGO H0175Y003AM, which uses the same CO5300 466 x 466 panel
(upstream pull request 435).

## Hardware

| Part | Connection | Source |
| --- | --- | --- |
| MCU | ESP32-S3R8, 8 MB PSRAM, 16 MB flash | [Waveshare wiki](https://www.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75), [hardware reference](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/main/docs/HARDWARE_REFERENCE.md) |
| Display | CO5300, QSPI CLK GPIO38, D0-D3 GPIO4-7, CS GPIO12, RST GPIO39, TE GPIO13 | [schematic](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/main/hardware/schematic/ESP32-S3-Touch-AMOLED-1.75-schematic.pdf), [pin_config.h](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/main/examples/arduino/libraries/board_config/pin_config.h), [BSP](https://github.com/waveshareteam/Waveshare-ESP32-components/blob/master/bsp/esp32_s3_touch_amoled_1_75/include/bsp/esp32_s3_touch_amoled_1_75.h) |
| Display RAM | 466 x 466, column offset 6 | ESPHome model in 2026.11.1, Waveshare BSP `esp_lcd_panel_set_gap(..., 0x06, 0)` |
| Touch | CST9217 at 0x5A, SDA GPIO15, SCL GPIO14, INT GPIO11, RST GPIO40 | schematic, hardware reference, BSP |
| Touch axes | mirrored in X and Y | Waveshare BSP `bsp_display_start` |
| I2C | SDA GPIO15, SCL GPIO14 | hardware reference, BSP |
| Power | AXP2101 at 0x34; LCD connector supply is VCC3V3 | schematic |
| Battery reading | AXP2101 fuel-gauge percentage, cell voltage and charging state, polled every 15 s over I2C | [board file](../packages/boards/waveshare-esp32s3-175.yaml), [battery integration](BATTERY.md) |
| Speaker | ES8311 at 0x18; NS4150B amplifier, PA enable GPIO46, active high | schematic, [board file](../packages/boards/waveshare-esp32s3-175.yaml), [ES8311 part](../packages/hardware/parts/es8311.yaml) |
| Microphones | ES7210 at 0x40; I2S MCLK GPIO42, BCLK GPIO9, LRCLK GPIO45, DOUT GPIO8, DIN GPIO10; MIC3 playback reference for `esp_aec` | schematic, [board file](../packages/boards/waveshare-esp32s3-175.yaml), [AEC transport](../packages/hardware/parts/es7210/aec.yaml) |
| Brightness | CO5300 command, no PWM backlight | hardware reference, BSP |
| IMU | QMI8658 at 0x6B | hardware reference |
| IO expander | TCA9554 at 0x20; PWR sense on EXIO4 | hardware reference |
| Buttons | BOOT GPIO0; PWR through the AXP2101 | hardware reference |
| USB | native USB on GPIO19/GPIO20 | hardware reference |

The official Arduino HelloWorld lights the panel without programming the
AXP2101, and the schematic ties the LCD connector to VCC3V3. The board file
therefore does not switch a separate display enable pin. Battery reading
uses template sensors that access the AXP2101 registers directly over I2C;
it does not require an ESPHome `axp2101` component. It enables the fuel
gauge, battery detection and VBAT ADC, without changing the power rails.
The battery device class and charging sensor feed the shared top bar.

Audio uses the shared ES8311 and ES7210 parts with the `aec` transport and
`esp_aec`. The amplifier stays enabled because this transport keeps the
speaker bus running. The playback reference gain is 24 dB, taken from the
other Waveshare ES8311/ES7210 boards; it has not been measured on this board.

The wiki page's "FT3168" line is a copy error: the same page, the
schematic, the hardware reference and the BSP all name the CST9217.

## Layout

- Square canvas 466 x 466, two columns of two cells, compact look.
- `DISPLAY_SHAPE: "round"` keeps the tiles, the top bar and the page bar
  inside the circle.
- The 1.75 inches are the diameter, so `DISPLAY_DPI` is 266.286.
- Brightness goes to the panel as a command. Standby defaults to 600 s
  and is dark, including at night.
- BOOT toggles standby. Wake when moved is on at first.
- Not included: TF card, RTC, the PWR key, the GPS of the -G variant.

## Tried

The display, touch and round UI have been tried on the real board.
Audio has been compiled but has not been tested
on the hardware. This does not establish speaker output, microphone input
or echo cancellation. Battery accuracy, rotation, brightness, standby and
Home Assistant integration still need their own hardware checks.

The branch targets ESPHome 2026.11.1, pinned in
[`screen_manager/Dockerfile`](../screen_manager/Dockerfile) and required by
[`packages/core.yaml`](../packages/core.yaml). The app's ESPHome month is
also enforced by
[`esphome_series.py`](../components/smart_display/esphome_series.py).
Earlier configuration and compilation trials with ESPHome 2026.12.2 were
experimental; that series is outside the current branch's supported month.

The earlier ESPHome 2026.12 trial used ESP-IDF 6.1. The panel's clock and
data lines are GPIO38 and GPIO4 to GPIO7, which are not the
ESP32-S3 SPI2 pins GPIO9 to GPIO14, so the quad-SPI fault reported for
boards wired to those pins is not expected here. A cold start still has
to show the page. Going back from a 2026.12 build to 2026.11 resets the
small settings the screen keeps.

## The Home Assistant app and editor

This branch lists `waveshare175` as experimental in
[`boards.yaml`](../boards.yaml). Its generated
[`boards.json`](../screen_manager/app/boards.json) includes the battery,
audio capabilities, round form and circular frame. **New screen** reads
that catalog and can offer the board with the app's pinned ESPHome.

The editor uses the round form for its page and firmware preview, and the
app-side renderer passes that form to the same preview. The initial grid
is two columns by two rows inside the circle. See
[the round layout measurements](RESPONSIVE.md#what-the-screen-tells-the-add-on)
and the implementation in
[`FirmwarePreview.vue`](../web/src/components/FirmwarePreview.vue) and
[`draw.mjs`](../screen_manager/app/drawer/draw.mjs).

Use the app and firmware from this branch together while testing this
experimental board. A local build uses `checkout/waveshare175.yaml`;
the generated installation entry is `packages/waveshare175.yaml`. A screen
built outside the app is added to Home Assistant's ESPHome integration by
hand, as described in [Easy setup](EASY_SETUP.md).
