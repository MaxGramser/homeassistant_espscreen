# NiceMCU-32S-DEV_2.8IPS, 2.8 inch, experimental

The **NiceMCU-32S-DEV_2.8IPS** (Sparkle IoT XH-32S module, ESP32-D0WD-V3, 4 MB flash, no PSRAM) is a 2.8-inch
240 x 320 IPS board with an ST7789(P3) panel on SPI and a **CST816D capacitive** touch controller on I2C. Its shape and
glass size match the CYD, but its pins do not: it is its own board, not an ESP32-2432S028. The vendor's repository is
[NiceMCU-01/NiceMCU-32S-DEV_2.8IPS](https://github.com/NiceMCU-01/NiceMCU-32S-DEV_2.8IPS) (schematic, `BoardConfig.h`
and an Arduino factory sketch that reports the board).

Community testing has not been finished on the glass yet, so the board is **experimental**.

## Install

Update Tessera Screen Manager and choose **NiceMCU · 2.8 inch, NiceMCU-32S-DEV_2.8IPS** (marked Experimental) in
**New screen**. Follow [Easy setup](EASY_SETUP.md) to create a profile with its own name, Wi-Fi references and unique
API/OTA keys, then flash it over USB or download the firmware for ESPHome Web. There is no touch calibration: the touch
panel reports pixels.

The remote package is `packages/nicemcu32s.yaml` and the checkout entry `checkout/nicemcu32s.yaml`. Both combine
`packages/core.yaml` with the board file `packages/boards/nicemcu32s.yaml`, which includes its hardware
`packages/hardware/nicemcu-32s.yaml`.

## Layout and capabilities

- Lying down 320 x 240, two columns of three cells; standing up 240 x 320, one column of four. The compact look at
  142.9 dpi, the size and resolution of the CYD.
- A PWM backlight on GPIO25 (active high, 1 kHz): brightness is a percentage, and standby, night mode, Sleep, Wake and
  the alert's flashes are enabled.
- The CST816D is capacitive, reports pixels, and is read through its interrupt line (GPIO36).
- No PSRAM, four MB of flash: camera pictures, snapshots and the media artwork stay out, as on the CYD.
- LVGL draws through 12 % of the screen (`LVGL_BUFFER_SIZE: "12%"`), the CYD's share.
- The BOOT key (GPIO0) is the standby key.

## Hardware references

| Part | Pins |
| --- | --- |
| Display (ST7789 240 x 320 SPI) | SCLK GPIO14, MOSI GPIO13, CS GPIO15, DC GPIO12; no reset line (shared with the module's EN) |
| Touch (CST816D, I2C 0x15) | SDA GPIO33, SCL GPIO32, interrupt GPIO36; reset shared with the module's EN |
| Backlight | GPIO25, active high PWM (the vendor sketch uses 400 Hz) |
| BOOT key | GPIO0 |

GPIO12 and GPIO15 are strapping pins of the ESP32; ESPHome logs its usual warning for them.

- The pin table and the panel are the vendor's `BoardConfig.h` and README:
  [NiceMCU-32S-DEV_2.8IPS](https://github.com/NiceMCU-01/NiceMCU-32S-DEV_2.8IPS).
- ESPHome's `mipi_spi` model `ST7789V` drives the panel (the vendor names it ST7789P3); ESPHome's `cst816` touchscreen
  platform reads the touch chip.
- A shop page: [NiceMCU-32S-DEV_2.8IPS](https://www.amazon.co.uk/DIYmalls-Capacitive-Display-Screen-NiceMCU-32S-DEV_2-8IPS/dp/B0H7W2JL1K).

## Who tried what

First report (2026-12-27): the board file was built with ESPHome 2026.11.1 and flashed over USB. The firmware boots,
Wi-Fi and the Home Assistant API connect, the CST816D initialises and is read on its interrupt, and the reporter
confirmed the screen draws its pages. Not yet checked on the glass: colour order in both orientations, the touch axes
in each orientation and the backlight's dimming curve. First joins on a GL.iNet GL-AX1800 dropped their association
repeatedly ("Not Associated"); with the router's "Enable Randomized BSSID" option off the board stayed associated
(2.4 GHz, 802.11b/g/n, 20 MHz, channel 11, WPA2).

## What to report while testing

1. A successful boot and appearance in Tessera.
2. Correct colours lying down and standing up.
3. Taps near each corner, slider drags and edge swipes, both ways up.
4. Dimming, standby and night mode (the backlight's PWM frequency is the vendor's 400 Hz or the 1 kHz above).
5. `sensor.<screen>_heap_free` with a full layout, any reset or Wi-Fi drop, and how long the screen stayed running.

Do not publish Wi-Fi passwords or API/OTA keys with logs.
