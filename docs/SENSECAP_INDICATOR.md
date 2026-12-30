# Seeed SenseCAP Indicator D1 series

The **SenseCAP Indicator** from Seeed is a 3.95-inch 480 x 480 touch screen with two chips inside: an ESP32-S3 with
8 MB flash and 8 MB octal PSRAM that drives the display, and an RP2040 beside it. It comes as four models: the **D1**,
the **D1S** with CO2 and air quality sensors, the **D1L** with a LoRa radio, and the **D1Pro** with both. Tessera runs on
the ESP32-S3 and uses the display, the FT6336U capacitive touch and the dimmable backlight.

A community member first ran this board file on a D1L with the GX panel (see "Who tried what" below). The project has
since tested it on Indicators of its own, buzzer included, and on a D1Pro with its sensors, so the board is **stable** and one of the recommended boards.

## Which board

- **The four models share one board file.** The display, the touch panel, the PCA9535 expander and the backlight are
  wired the same on all four, as ESPHome's device page for the Indicator and Seeed's own firmware describe them; what
  tells the models apart is on the RP2040 (the sensors, which the screen finds by itself) or unused here (the LoRa radio
  of the D1L and the D1Pro). So New screen does not ask which model it is. The D1, the D1L and the D1Pro have been tried.

## Which panel

Seeed fits the Indicator with one of two panels, **GX** or **DX**, and sells both under the same model numbers: the
label on the back does not say which one is inside. Seeed moved to GX in July 2025 and says most of its stock has it, so
GX is what New screen has chosen already; take DX only when the touch says so (below):

- **GX** (the default) is an ST7701S that the screen sets up over a small SPI bus, through ESPHome's
  `SEEED-INDICATOR-D1` model. This is the panel the project has tested.
- **DX** sets itself up and takes only the picture. Its touch panel answers at another address (0x38 instead of 0x48).
  Both differences come from Seeed's own firmware, which asks the same question when it is built. No DX panel has been
  seen here yet.

**The touch tells them apart.** A screen built as GX that answers your finger has the GX panel, whatever its colours
look like. Built as DX, that same screen answers no touch, and it stays blank once its power was off: nobody sets the
panel up any more, and until then it only kept the setup of the firmware before. Build it again with GX then; the
screen is still on your Wi-Fi, so this needs no cable.

## The panel's reset

Pale colours with an earlier picture behind the page are no sign of a DX panel. They are a GX panel that was not reset
before its setup. The panel wants the software reset (command 0x01) first. ESPHome 2026.9.0 always sent it. Since
2026.11 the driver sends it only for a display without a `reset_pin`, and the board had one, so from app 0.4.111 to
0.4.123 a screen could come up pale after its power was off, and another time not (GitHub #512, and
[esphome/esphome#24013](https://github.com/esphome/esphome/issues/24013) for the same panel outside Tessera). The board
file therefore gives the display no `reset_pin` and holds the panel's reset line (expander line 5) high. Do not give it
back in an Override YAML. `tests/test_st7701s_reset.py` guards it for every board with this panel driver.

Measured on 2026-12-13 on a D1 of the project with the GX panel, firmware 0.77.0, six coloured tiles and the dark look:

| Build | What was done | Colours |
|---|---|---|
| with `reset_pin` (0.4.123 as released) | restarted, power never off | right |
| with `reset_pin` | two cold starts, 38 s and some 20 s without power | wrong both times: bright green and yellow tiles, small text hard to read |
| with `reset_pin` | restarted after that | still wrong |
| without `reset_pin` | installed over the wrong state, power never off, done twice | right again |
| without `reset_pin` | two cold starts, 28 s and 61 s without power | right |
| the DX choice on this GX panel | installed, power never off | right, and no touch: "touchscreen is marked FAILED" |

The DX choice was not tried with the power off in between.

## Install

Update Tessera Screen Manager and choose **SenseCAP · 4 inch, Indicator D1, D1S, D1L, D1Pro** among the
recommended boards in **New screen**, then its panel ("Which panel" above). Follow [Easy setup](EASY_SETUP.md) to create a profile with its own name, Wi-Fi
references and unique API/OTA keys.

The Indicator shows two USB serial devices through its one USB-C port: a CH340 for the ESP32-S3, and the RP2040's own,
which may call itself `INDICATOR RP2040`. Choose the CH340 one for the screen itself. Keep Seeed's
[recovery instructions](https://wiki.seeedstudio.com/SenseCAP_Indicator_How_To_Flash_The_Default_Firmware/) at hand
before you replace the factory firmware.

## The buzzer

The RP2040 drives the buzzer. After the installation New screen offers one more step, **Give the buzzer its sound**:
two clicks put Tessera's firmware on the RP2040 through its own USB port, over the same cable
([BOARD_STEPS.md](BOARD_STEPS.md)). From then on the buzzer is the screen's speaker: it plays the doorbell's chime, the
sounds of alerts chosen under Events and a plugin's sounds, at the **Volume** under Extras
([SECOND_CHIP.md](SECOND_CHIP.md)). It also ticks under your finger: a tick for a press, a softer one for every step of a
slider. **Tap sound** under Extras turns that off. The step can be put off; the screen works without it, without sound, and the step
waits in the screen's menu. Seeed's firmware on the RP2040 is replaced by it and goes back the same way.

## The sensors

A **D1S** and a **D1Pro** measure CO2 and air quality (the VOC index) inside the screen. Temperature and humidity come
from a **loose sensor in the box**, on a cable, because the screen itself is warm. The firmware of the step above reads
all of them, and they become sensors of the screen in Home Assistant: **CO2**, **VOC index**, **Temperature** and
**Humidity**. The screen restarts once when it finds them. Put them on a page like any other sensor.

**Where the loose sensor goes.** Seen from the back there are two white ports behind the stand, with the USB-C port
between them. The sensor goes into the one on the **right**. It fits in the left one too, but that is for analog sensors.
New screen shows this in a step of its own and says so when the sensor sits in the wrong port. The screen can stay on.

The VOC index compares the air with what this room usually is: 100 is usual, higher is worse. It says nothing for about
the first minute and needs some hours to learn. The CO2 sensor needs fresh air in the room now and then to stay right.
How it all works is in [SECOND_CHIP.md](SECOND_CHIP.md).

In the browser's list the CH340 is called `USB Serial`. When the RP2040's port is chosen in **New screen**, the page
says at once that it is the board's second chip and asks for the port again: it knows the port by its USB ids
(2886:0050). That port takes no bytes at all, so a flasher that waits for its write to end waits for ever on it, which
is why the page gives the chip on any port 20 seconds to answer.

The remote package is `packages/sensecapd1.yaml` and the checkout entry `checkout/sensecapd1.yaml`. Both combine
`packages/core.yaml` with the board file `packages/boards/seeed-sensecap-indicator-d1.yaml`, which takes the ESP32-S3's
memory settings from `packages/hardware/esp32s3-rgb.yaml`.

## Layout and capabilities

- A square 480 x 480 canvas at 172 dpi, the standard look, two columns of three cells. It turns a quarter as well as a
  half, and the touch turns with the picture.
- The backlight is a PWM pin (GPIO45) at 100 Hz: brightness is a percentage, and standby, night mode, Sleep, Wake and the
  alert's flashes are enabled.
- The FT6336U reports pixels, so there is no touch calibration. Both of its axes run opposite to the display's, which the
  board states once (`TOUCH_MIRROR_X`, `TOUCH_MIRROR_Y`); do not add a second correction in an Override YAML.
- LVGL draws through an eighth of the screen (`LVGL_BUFFER_SIZE: "12%"`), which keeps room inside the chip.
- Pictures: camera tiles, an alert's snapshot and media artwork, and with them the sounds the screen downloads.
- The user button on the side (GPIO38, low while pressed) is the standby key: a press puts the screen in standby or
  wakes it (`features/standby-key.yaml`, firmware 0.64.0+).
- Air sensors on a D1S and a D1Pro (above).
- Not configured: the LoRa radio, and on the RP2040 other sensors in the Grove ports and the microSD slot. The Indicator
  has no battery.

## Who tried what

[@sillevl](https://github.com/sillevl) ran this board file on a D1L with the GX panel (SKU 114993070) and checked the
colours, taps in the corners and the middle, sliders, page buttons and edge swipes, the settings and detail cards,
rotation, brightness, standby and the wake by touch, a cold start, settings that stay after a restart, Wi-Fi, the
encrypted API, layouts from Tessera and normal use over time (#277). An update over Wi-Fi and a layout at the screen's
largest have not been tried, and neither has the DX panel.

The project has a D1Pro of its own (2026-12-29).

## Hardware references

| Part | Pins or address |
| --- | --- |
| I2C bus | SDA GPIO39, SCL GPIO40, 100 kHz |
| PCA9535 expander | 0x20, ESPHome's `pca9554` with `pin_count: 16` |
| Panel setup (SPI) | clock GPIO41, data GPIO48 |
| Panel chip select and reset | expander lines 4 and 5; the reset is held high |
| FT6336U touch | ESPHome's `ft5x06`, 0x48, polled every 20 ms (its interrupt is expander line 6) |
| Touch reset | expander line 7, held high |
| Backlight | GPIO45, PWM, active high |
| LoRa chip select | expander line 0, held high so a radio stays off the bus |
| RP2040 reset | expander line 8, held high |
| Serial line to the RP2040 | GPIO19 out, GPIO20 in, 921600 baud |

- [ESPHome's device page for the Indicator](https://devices.esphome.io/devices/seeed-sensecap/), with the four models.
- [Seeed's product sheet for the D1L](https://files.seeedstudio.com/Bazaar/product_pdf/114993070.pdf).
- [Seeed's ESP32 firmware](https://github.com/Seeed-Solution/SenseCAP_Indicator_ESP32), whose board options list the
  D1 and D1S, the D1L and D1Pro, and the GX and DX panels.
- [ESPHome MIPI RGB](https://esphome.io/components/display/mipi_rgb/), model `SEEED-INDICATOR-D1`: the panel's init
  sequence, its RGB pins and its porches; the pixel clock is 16 MHz.

## What to report while testing

1. Which model it is (D1, D1S, D1L or D1Pro), a successful boot and appearance in Tessera.
2. Correct colours and a stable picture across several page changes and cold starts.
3. Taps near each corner and in the middle, slider drags and edge swipes, and the quarter-turn setting.
4. The brightness setting across its range, standby after the timeout and the wake by touch, and night mode.
5. `sensor.<screen>_heap_free` with a full layout, any reset or Wi-Fi drop, and how long the screen stayed running.

Do not publish Wi-Fi passwords or API/OTA keys with logs.
