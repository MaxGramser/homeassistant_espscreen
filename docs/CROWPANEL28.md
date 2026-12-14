# Elecrow CrowPanel Advance 2.8 inch, ESP32-S3, experimental

The CrowPanel Advance 2.8-inch (DIS01728A-1) has a 320 x 240 ST7789 display, FT63x6 capacitive touch, 16 MB flash
and 8 MB PSRAM. This is not the earlier CrowPanel 2.8-inch ESP32 board. The wiring follows a working ESPHome
configuration for this model. Tessera has started on one screen; touch and other hardware acceptance are still in
progress.

The profile is **experimental**. Once it is available in the installed version of Tessera Screen Manager, choose
**CrowPanel, Advance 2.8 ESP32-S3** in New screen and follow [Easy setup](EASY_SETUP.md). Until then a developer can
build `checkout/crowpanel28.yaml` from this checkout. Do not overwrite an existing screen's configuration.

## What the profile uses

| Part | Wiring and settings |
| --- | --- |
| ST7789V display | SPI clock GPIO42, data GPIO39, CS GPIO40, DC GPIO41, reset GPIO3, 20 MHz, BGR and inverted colours |
| FT63x6 touch | I2C SDA GPIO15, SCL GPIO16, address 0x38, polled |
| Backlight | GPIO38 PWM, minimum power 7%, zero stays off |

The starting grid is two columns by three rows lying down and one by four standing up, using the compact look at
143 dpi. The FT63x6 uses the native 240 x 320 display dimensions for touch, and LVGL rotates both display and touch.
An earlier profile used the dimensions the other way round: a center tap on the glass registered at (109, 88).
With the native dimensions, two center taps registered at (168, 131) and (159, 124) on the 320 x 240 landscape
screen, and the controls were usable. Standing up and longer use still need testing.

The profile does not yet enable the speaker, microphone, optional radio modules or camera pictures.

## Before calling it working

1. Build the profile, identify the intended USB port and flash only after saving the existing configuration and
   confirming the board and port.
2. Check the image, colours, backlight brightness, standby and wake.
3. Check taps in all four corners, slider drags and page swipes, both lying down and standing up. In particular,
   verify that a tap lands where it was made.
4. Connect to Home Assistant and try a real layout. Check free heap and run the screen for a while.

Never include Wi-Fi passwords or API and OTA keys in a report.

[Elecrow's product page](https://www.elecrow.com/crowpanel-advance-2-8-hmi-esp32-ai-display-320x240-artificial-ips-intelligent-touchscreen.html)
lists the display and memory specifications.
