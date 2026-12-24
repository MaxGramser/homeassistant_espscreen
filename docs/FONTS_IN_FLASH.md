# Letters and icons stay in the flash

How a screen that runs its firmware from PSRAM draws its fonts, since firmware 0.79.0: `components/smart_display/font_flash.py`
(the build), `glyph_flash.h` (the rules, free of LVGL, with a test) and `glyph_flash.cpp` (the flash and the fonts).

## Why

A board with an RGB panel or an ESP32-P4 has `execute_from_psram`: while the flash is written, nothing can be read from it, so
ESP-IDF copies all code and all fixed data to PSRAM at boot and the panel keeps its picture. It copies all of it or none.
ESPHome writes a font as one array of fixed data, so every letter and icon of all 17 fonts stood in PSRAM for as long as the
screen was on, drawn or not: 1,007 KB on a 4-inch board with 8 MB. That is the room photos, cameras and sound need (GitHub #615).

## How

- **The build.** `font_flash.py` gives the linker a script of its own, in front of ESP-IDF's: the linker hands a piece of data
  to the first script that asks for it. The font arrays get addresses from 0x1000 on. ESP-IDF reserves every address below
  0x10000000 for parts of an image that are not loaded (`should_load` in `bootloader_support/src/esp_image_format.c`), so the
  arrays are in the firmware file, its checksum covers them, an update over Wi-Fi brings them, and every bootloader passes
  them over. No partition and no step of its own. `esptool image-info` lists them as PADDING; it may cut them in two to fill
  the gap in front of the code, so `Segments` reads the headers of the image that runs.
- **The screen.** `glyph_flash::hook` takes over one function of every font, the one LVGL asks for a glyph's picture. The
  glyph tables (which characters there are, their sizes) stay in PSRAM, so laying text out costs what it did. A picture is
  read the first time it is drawn, and kept in one block, the newest over the oldest (`Ring`): an eighth of
  what all fonts take and 128 KB at the least, 1 MB on a board with 32 MB of PSRAM (`keep_bytes`). One block, taken once at
  boot, so PSRAM never falls to pieces.
- **Pages prepared ahead bring theirs along** (`ahead`): under "Preparing pages" the labels of each page are read at once, so
  the first turn to it has little or nothing left to read. They take three quarters of the block at the most.
- **A small glyph brings its neighbours** (`piece_of`): a letter is about 100 bytes, and asking the flash takes longer than
  reading them. The 2 KB it stands in hold some twenty letters of its font.

Only LVGL's drawing goes through this. Nothing else may read `Glyph::data` on these boards: it holds a place in the image, not
in memory. LVGL draws on one task (`LV_DRAW_SW_DRAW_UNIT_CNT` 1), which is why `Ring` needs no lock.

A board that runs from its flash (the CYD and the other small ones) needs none of this: its fonts were never copied. The
editor's preview and the renders on a PC keep ESPHome's own way too.

## Measured

On a SenseCAP Indicator D1 (ESP32-S3, 8 MB of PSRAM, an RGB panel of 480 x 480), 2026-12-24, the same code and layout with the
fonts in PSRAM and in the flash; milliseconds from a page switch to the finished page on the glass, median and slowest tenth:

| Pages | In PSRAM | In the flash |
|---|---|---|
| five demo pages, first time after a start | 93 / 123 | 97 / 128 |
| the same, after that | 59 / 76 | 61 / 77 |
| five pages of controls, first time | 71 / 90 | 72 / 93 |
| the same, after that | 67 / 75 | 69 / 76 |

Ten pages together read 70 KB. Showing the first one took 12 ms of reading, each new one after it about 1 ms, a page seen
before none; one read takes 0.5 ms at most. 

On a Guition 10.1 (ESP32-P4, 32 MB), two pages of 32 and 18 tiles with no icon twice, one with the large size, against the
fonts in PSRAM (median): 128 against 126 ms. Without `ahead` the first turn to a page read 42 pieces in 13 ms and took 147 ms;
with it that turn reads nothing and takes 134 to 137 ms, and preparing the page took 33 ms in all. Three such layouts, 150 different icons, came to about 155 KB.

A home app that puts its own pages back right after a restart spoils such a measurement: look which pages are on the glass.

To measure it again: a build with `SWIPE_PROFILE` ([SWIPE_PROFILE.md](SWIPE_PROFILE.md)) says so after
every page switch, and any screen in Debug mode every five minutes in its health lines (`glyphs read=`).

## When you change something

- A new font needs nothing: every font of the build goes along (`_fonts` in `components/smart_display/__init__.py`).
- ESPHome names the arrays (`uint8_t_id_3`); the script takes the names from the configuration. If a new ESPHome writes fonts
  another way the arrays stay in PSRAM and the screen draws them ESPHome's way: the boot line `KB of glyphs stay in the flash`
  is then missing, and `esptool image-info` shows no large PADDING part.
