# The SD card

> Managing the card from the app (what is on it, photos in, files out) is docs/STORAGE.md.

A board with a microSD slot can give it to plugins: a photo frame whose photos stay in the screen, a list someone keeps
on a card. The core does nothing with a card itself. This page is how the slot works, what a plugin may ask, and the
recipe for another board. How a plugin uses it is in the plugins repository, docs/FIRMWARE_API.md, "The SD card"; its
example there is the plugin `sd_photos`.

## The rules

- **A plugin only reads, and nothing formats.** The card is the person's, with photos that may be the only copy. The one that
  writes is the link to the app (docs/STORAGE.md), in Tessera's own folder by itself and elsewhere only when a person asks:
  a file goes beside its place, is read back and renamed, never over another. A card that cannot be read stays as it is.
- **Nothing happens while the screen starts.** The slot's pins, its task and its memory are touched at the first question: a
  plugin's, or the link's first look half a minute later. On a Guition 4848S040 the card shares two wires with the panel's
  setup, which is long over by then.
- **A card never hangs.** Before the screen starts again (an update, Restart) the slot finishes what it is at and lets go. A
  crash can still cut a write off, and a card that waits for the rest of its block answers nothing any more; the slot then
  sends it on its way (`free_the_card_`).
- **The card has a bus of its own.** It is read over SPI, also where the slot hangs on the pins of an ESP32-P4's SDMMC
  controller. That controller carries the Wi-Fi of every P4 screen (the ESP32-C6 beside it) and does one command at a
  time, so a card that answers slowly or breaks off would hold up the network. SPI is slower than the four data lines,
  and it is the same on every chip.
- **A card nobody uses costs nothing.** Two seconds after its last work the slot lets go of its file system, its bus and its
  one buffer of 8 KB, 11 KB inside the chip on a Guition 4848S040 (92 KB free against 81, 2026-12-13). The card keeps its
  power and the slot goes on saying it is there. A look is then one question over the four wires by hand (CMD13,
  `ask_by_hand_`): the same card answers two zeros, one that was out in between does not. Work brings it back in 0.16 s.
- **No name of a file goes into the log.** It may end up in a report.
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
| `components/sd_card/progressive.h` | A JPEG smaller than it is, also a progressive one, from memory or through a window of a few KB: what Espressif's library lacks. Free of hardware. `tests/test_progressive.py` compares it with Pillow. |
| `components/sd_card/fat_volume.h` | Writing: the few calls docs/STORAGE.md needs, on FatFs. `tests/test_fat_volume.py` runs it with ESP-IDF's own FatFs on a card in memory, full, pulled out and without power at any single write. |
| `components/smart_display/plugin_api.h` | `tessera::sd`, the plugin API's names for it (0.33). |
| `components/smart_display/plugin_host.cpp` | "Photos of the SD card": the places with an address `sd:/...`, which are no part of the question to the app. |

## A photo on a place

`ui::set_picture(place, "sd:/photos/a.jpg")` is a picture as any other: the place keeps what it showed until the photo
is there, `on_picture` says what came of it, and the picture store keeps it within the same budget (docs/PICTURES.md,
"Memory"). What differs is who makes it. The screen reads the file into PSRAM, decodes it at
about the place's size, turns it as the camera noted, cuts it to the place and rounds its corners. The app never hears
of it and the network is not used.

Two decoders, by what the file is:

- **Baseline**, what phones and cameras write: Espressif's `esp_new_jpeg`, which scales and turns while it decodes.
  A little under its own height that decoder leaves out rows of the photo, so above 7/8 of its own size a photo is decoded
  whole and brought down the rest by `place` (`SCALED_MOST` in `photo_fit.h`, issue 646).
- **Progressive**, what many websites save (photos from Unsplash, for one): `progressive.h`. Such a file holds the photo
  in rounds, the coarse parts first, and a screen needs only the first of them. A block of 8 x 8 pixels comes out as 1, 2,
  4 or 8 pixels a side, the least that fills the place or the most the free memory holds, and only the frequencies of
  that size are kept. So 36 megapixels take 1.7 to 6.8 MB, where a decoder of the whole photo takes over 100. No library
  for this chip did that: JPEGDEC gives a progressive photo at an eighth alone, and lowzag's own figures are four times
  the memory.

**A file that has no room in memory** is read while it is decoded, 8 KB at a time, by our own decoder for both kinds: a
phone's photo of 5 MB on an ESP32-S3 with about 4 MB free. Only the part its place shows is kept, so 36 megapixels fit too.

One photo is made at a time. One that nothing shows any more leaves the line at once, and its decoding stops at the next
row. One that did not come is not tried again until a card comes up anew, or a minute later when only the memory was short
(`sd_files::Missed`).

With `ui::dissolve(place, ms)` (plugin API 0.34) the next photo comes through the one before it, on an ESP32-P4 and on an
ESP32-S3 with an RGB panel (docs/MOTION.md, "A dissolve").

`SHOWN`: it is on its place. `NONE`: no card, or no such file. `FAILED`: the file is no JPEG this reads (a PNG, an
iPhone's HEIC, CMYK), or it is too large for the memory that is free. A photo of up to 16 MB is tried, when the file,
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

   `SD_SPI_HOST` (2, or 3) is the chip's SPI controller for the card: one the display does not have. A panel that uses its
   wires only to start may share them with the card (`allow_other_uses`), as the Guition 4848S040's does.

Not possible this way: a slot on the bus a panel keeps using (the reTerminal E1001 and Sticky), one whose chip select hangs
on an IO expander (several Waveshare boards), and one behind a second chip (the SenseCAP Indicator).

## Which boards

| Board | Wiring from | Tried with a card |
|---|---|---|
| Guition JC4880P443 | Guition's BSP | yes, 2026-12-12 |
| Guition JC1060P470 and V2, JC8012P4A1, V2 and V3 | Guition's BSPs, the same pins | no |
| Seeed reTerminal D1001 | Seeed's BSP | no |
| Guition 4848S040 (ESP32-S3) | tried on the board: CLK 48, MOSI 47, MISO 41, CS 42 | yes, also written, 2026-12-12 |

On the JC4880P443 (a rev3 chip, 20 MHz SPI), with two progressive photos of Unsplash on a 16 GB exFAT card: 24 megapixels
(4.8 MB) read in 3.5 s and decoded in 1.2 s at an eighth, 3.7 s at a quarter; 36 megapixels (3.1 MB) in 2.3 s, and 1.7 s
or 5.2 s. Two photos of an iPhone (baseline, 24 megapixels, 5 MB, held upright) stood the right way up: read in 3.4 to
3.8 s, decoded in 3.3 to 3.5 s. At least 17 MB of PSRAM stayed free. A card taken out was noticed, another one put in was
read without a restart, and with the slot empty the screen started and ran as it always does. A card comes up in 70 to 170 ms. An old 2 GB card on FAT16 reads too: its
OCR claims the addressing of a large card and its CSD that of a small one, and the CSD is right (`card_up_`).

On the Guition 4848S040, with the same card: photos of 24 megapixels in 7 to 10 s and one of 36 (progressive) in 5.5 s, with
at least 2.7 MB of PSRAM free. A file of 128 KB is written, read back and renamed in 0.4 s, and 5 MB in 19 to 30 s while
photos went by. Eight restarts in the middle of a write, four of them without a word to the firmware: the card came back
each time, and every other file on it was byte for byte as before.
