# Elecrow ESP32 Terminal 3.5 RGB, experimental

The Elecrow CrowPanel ESP32 Terminal 3.5 RGB (DLC35010R) has an ESP32-S3, 16 MB flash, 8 MB PSRAM, a 480 x 320
ILI9488 display on a 16-bit parallel bus, and FT6236 capacitive touch. It is not the 3.5-inch SPI terminal.

Choose **Elecrow ESP32 Terminal 3.5 RGB** in New screen and follow [Easy setup](EASY_SETUP.md). Touch reports pixels,
so no calibration is needed. The default grid has two columns and two rows lying down, and one column and three rows
standing up. The GPIO46 backlight uses PWM. The BOOT button is the standby key.

The microSD slot uses SPI: clock GPIO42, MOSI GPIO2, MISO GPIO41 and chip select GPIO1. The slot is available to the
app and to plugins as described in [The SD card](SD_CARD.md). The buzzer is not used.

An earlier version of this board support booted and touch was aligned on a board. The current firmware, including the
SD slot and standby key, still needs a build and hardware acceptance: test touch at the corners and dragging, colours,
both orientations, the backlight, standby and an SD card. Camera pictures and a full layout also need testing.

[Elecrow's board documentation](https://www.elecrow.com/wiki/esp-terminal-with-35inch-rgb-capacitive-touch-display.html)
lists the hardware and wiring.
