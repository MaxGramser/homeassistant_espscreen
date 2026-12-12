# The SD card

A board with a microSD slot can give it to plugins: a photo frame whose photos stay in the screen, a list someone keeps
on a card. The core does nothing with a card itself. This page is how the slot works, what a plugin may ask, and the
recipe for another board. How a plugin uses it is in the plugins repository, docs/FIRMWARE_API.md, "The SD card"; its
example there is the plugin `sd_photos`.

## The rules

- **Read only.** The card is the person's, with photos that may be the only copy. Nothing writes, deletes or formats,
  and there is no call for it. A card that cannot be read stays as it is.
- **Nothing happens until a plugin asks.** The slot's pins, its task and its memory are touched at the first question
  (`tessera::sd::card()`, a folder, a file or a photo). A screen without such a plugin starts and runs as it did.
- **The card has a bus of its own.** It is read over SPI, also where the slot hangs on the pins of an ESP32-P4's SDMMC
  controller. That controller carries the Wi-Fi of every P4 screen (the ESP32-C6 beside it) and does one command at a
  time, so a card that answers slowly or breaks off would hold up the network. SPI is slower than the four data lines,
  and it is the same on every chip.
- **The main loop never waits.** One task lists, reads and decodes, one question at a time; the answers are handed over
  on the loop.
- **A question goes with its owner.** A `Folder` or a `File` is a member of a tile, a card or a saver. When that leaves
  the glass the question is dropped, and its answer is never heard.

## The pieces

| File | What |
|---|---|
| `components/smart_display/sd_files.h` | What the screen's code asks and gets: `State`, `Job`, `Folder`, `File`, the rules for a path and a name, the address `sd:/...`. Free of hardware. `tests/test_sd_files.cpp`. |
| `components/sd_card/` | The slot of a board, an ESPHome component: the pins, the task, the card that comes and goes, FAT, the decoder. Proven on the bench. |
| `components/sd_card/photo_fit.h` | A photo for its place: which way up its EXIF says it is, the size asked of the decoder, the cut, the scale and the corners. Free of hardware. `tests/test_photo_fit.cpp`. |
| `components/smart_display/plugin_api.h` | `tessera::sd`, the plugin API's names for it (0.33). |
| `components/smart_display/plugin_host.cpp` | "Photos of the SD card": the places with an address `sd:/...`, which are no part of the question to the app. |

## A photo on a place

`ui::set_picture(place, "sd:/photos/a.jpg")` is a picture as any other: the place keeps what it showed until the photo
is there, `on_picture` says what came of it, and the picture store keeps it within the same budget (docs/PICTURES.md,
"Memory"). What differs is who makes it. The screen reads the file into PSRAM, decodes it with Espressif's software
decoder (`esp_new_jpeg`, which scales and turns while it decodes, so a photo of twelve megapixels never stands whole in
memory), cuts it to the place and rounds its corners. The app never hears of it and the network is not used.

One photo is made at a time. One that nothing shows any more is dropped. One that did not come is not tried again until
a card comes up anew.

`SHOWN`: it is on its place. `NONE`: no card, or no such file. `FAILED`: the file is no baseline JPEG (a progressive one,
a PNG, an iPhone's HEIC), or it is too large for the memory that is free. A photo of up to 16 MB is tried, when the file,
the decoded picture and 2 MB for everything else fit in the free PSRAM.

## What a card must be

FAT32 or exFAT, which is how every card comes from the shop (up to 32 GB the one, above it the other) and what cameras,
phones and computers write, with a partition table of either kind (MBR or GPT). Anything else (NTFS, APFS) is
`UNREADABLE`, and the log says what the card holds. File names are UTF-8.

ESP-IDF's FatFs can read exFAT and GPT but has both switched off in a header no build option reaches, so the build makes
FatFs from a copy of ESP-IDF's own sources with those two lines changed (`EXFAT_CMAKE` in
`components/sd_card/__init__.py`). Another ESP-IDF whose lines read otherwise stops the build there.

## A board with a slot

1. Take the pins from the board's schematic or its vendor's code. The board file (or the hardware file several boards
   share) includes the part `packages/hardware/parts/sd-card.yaml` and states what differs from its defaults, which are
   the pins every ESP32-P4 board has its slot on:

   | Substitution | What | Default |
   |---|---|---|
   | `SD_CLK_PIN` | the card's clock | 43 |
   | `SD_CMD_PIN` | its command line, SPI's MOSI | 44 |
   | `SD_D0_PIN` | its first data line, SPI's MISO | 39 |
   | `SD_D3_PIN` | its fourth data line, SPI's chip select | 42 |
   | `SD_DETECT_PIN` | low with a card in | -1, none: the card itself is asked |
   | `SD_POWER_PIN` | high switches the card's supply on | -1, always on |
   | `SD_LDO_CHANNEL` | an ESP32-P4's own regulator for the slot's pins | 4; 0 for none, as on every other chip |

2. `python3 tools/generate_entries.py` and `python3 tools/generate_board_shapes.py`: the board's entries take the
   component, and the app knows the feature `sd_card`, so the plugins that need it fit.
3. Try it with the plugin `sd_photos` and write what was tried below.

Not possible this way: a slot on the panel's own SPI bus (the reTerminal E1001 and Sticky), one whose chip select hangs
on an IO expander (several Waveshare boards), and one behind a second chip (the SenseCAP Indicator).

## Which boards

| Board | Wiring from | Tried with a card |
|---|---|---|
| Seeed reTerminal D1001 | Seeed's BSP | no |
| Guition JC4880P443, JC1060P470 and V2, JC8012P4A1, V2 and V3 | Guition's BSPs | no |
