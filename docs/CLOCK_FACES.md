# Clock faces

A screen with 8 MB of flash or more has one library of clock faces that the clock tile and the screensaver share. A
face is written once, in `components/smart_display/module_clock_faces.cpp`, and draws into a room of any size: the
whole card of a clock tile, with its padding and its rounded corners, or the whole glass of the screensaver. What a
face draws follows the shape of that room, so a face on a tile uses the card the way the screensaver's faces use the
glass. A board with 4 MB of flash has no room for the library: it keeps the four faces it had on its tiles and the
digital clock on its screensaver.

## The faces

| Face | Key | Tile | Screensaver | What it draws |
| --- | --- | --- | --- | --- |
| Rim | `analog` | yes | | The card is the dial. Its ticks follow the card's rounded outline and the hands reach the ticks. |
| Round dial | `dial` | yes | | A calm round dial, the day beside it on a wide card and under it on a tall one. |
| Dots | `digital` (tile), `dots` (screensaver) | yes | yes | The time in a grid of dots over the whole room, any size without a font. |
| Stack | `stack` | yes | yes | The time as large as the room allows, the hours over the minutes on a room about as tall as wide. |
| Corner | `corner` | yes | | A card like every other: the day where a card has its name, the time where it has its value. |
| Ring | `ring` | yes | yes | The hour so far as a track along the room's outline, the time and the day in the middle. |
| Fan | `fan` | yes | yes | The hour so far as a soft field that sweeps from 12 to the minute hand, into the corners. |
| Sun | `sun` | yes | yes | The outline is the whole day, noon at the top: the daylight from Home Assistant's sun, a sun at the hour. |
| Words | `words` | yes | yes | A word clock: a grid of letters with the time lit in words, to the five minutes, and nothing else. The grid fills the room, a square one to its edges, in the largest letters its cells take. Dutch on a Dutch screen, English on every other. |
| LCD | `lcd` | yes | yes | Grey-green seven-segment digits with their unlit segments, and the day above them. |
| Wandering hour | `wander` | yes | yes | The hour itself travels along a scale of the minutes; where it stands is the minute. Lying, the hour is as large as the room above the scale allows (one cell of a small grid gets a smaller hour) and keeps the card's padding at either end. |
| One dot | `onedot` | yes | yes | An empty room with one gold dot at 12 and two slim hands. |
| Pride | `pride` | yes | yes | The Progress Pride flag over the whole room, its stripes and its chevron, with white hands. |

On a tile, three faces of the library take the place of the face they replaced: `analog` draws the rim, `dial` the
round dial and `digital` the dots. A tile saved with one of those keys keeps its key, and a screen without the library
draws the face it always drew. The flip clock and the bedside clock stay as they were. The screensaver keeps its own
digital clock beside the library's dots, and its Glass, Classic and Bauhaus.

A face that fills its room ends on the card's rounded corners (`web/wasm/test_clock_corners.mjs` looks at every face, lit
and in ink). A new clock tile starts with the fan. A screen without the library draws it as the round dial.

## How a face is drawn

- `clock_faces::draw_face(stage, face, room, tones, now, sun)` draws one face whole into `stage`, an object the size of
  the room that the caller cleans first. `Room` is the room's size, its padding and its corner radius, `Tones` the
  colours to draw in, `SunTimes` the sunrise and sunset for the sun face.
- A tile (`render_library` in `clock_tile_lvgl.h`) gives the card's own size, padding and radius, and the card's
  tones. The face is drawn again every minute, and again on a change of look.
- The screensaver (`clock_faces::draw`) gives the glass, a margin of a twentieth of its short side and square corners,
  and the tones of the face's look (dark, light or the screen's own).
- Every size follows the room. Every letter is one of the board's fixed font steps, the largest that fits. The clock
  tile has a digit step of its own, `tile_digits` (`FONT_TILE_SIZE`, docs/RESPONSIVE.md), sized for a clock card of
  two cells, so the time fills the card between the setpoint step and the display step.
- Colours come from `theme.h`: the card's roles, Home Assistant's colours for the accent and the sun, and
  `CLOCK_LCD`, `CLOCK_LCD_INK`, `CLOCK_LCD_GHOST` and `CLOCK_GOLD` for the LCD and the one dot, and `PRIDE_*` for
  the colours of the Progress Pride flag. On e-paper each takes its
  tone of ink.
- No face of the library has a moving seconds hand: a tile and the screensaver draw it once a minute.
- The editor draws none of these faces itself. A clock tile is the firmware preview's own card. The screensaver's
  picker and its picture of the glass hand a preview made for the screen's glass the message a screen gets, let it show
  its screensaver (`preview_saver` in `web/wasm/firmware_preview.cpp`, `web/src/wasm/saver.ts`) and show those pixels, so
  the editor shows each face exactly as the screen does.

## On the wire

- A screen with the library says `clock_library` in its hello (module `clock_faces`).
- A tile's display is one of the keys above. The catalogue (`catalogue/screen.yaml`) sends a screen without
  `clock_library` the face named in `else`.
- The sun face of a tile gets today's sunrise and sunset as the sun's own tile does (`rise`, `set` in its extras).
- The screensaver's face is `cf.f`. The library's faces go only to a screen with `clock_library`
  (`screen_saver.LIBRARY_FACES`); the sun face carries `cf.sr` and `cf.ss`.
- The screensaver's card on the screen's settings page holds up to 20 options on a screen with the library
  (`saver_menu.LIBRARY_MAX_OPTIONS`, `MAX_OPTIONS` in `saver_menu.h`), 12 on an older one.

## The clock's page

On a screen with 8 MB of flash or more (module `clock_page`, docs/MODULES.md), a tap or a hold on a clock tile opens
the clock's own page, as a hold opens any tile's card. A tile whose tap is set to do nothing opens it only when held. A
screen with 4 MB of flash has no room for it: its clock tile does nothing under a finger.

- **What it shows.** The time as large as its room allows, the seconds beside it in the accent and a scale of 60 ticks
  under it that fills with the minute's seconds, the day with its year, and the time zone with its offset from UTC.
  Four slim bars say how far the day, the week, the month and the year have come. Nine facts stand on small cards: the
  ISO week and how many weeks the year has, the day of the year, the month and its quarter, leap year (with the four
  years of its cycle), the time zone, the next change of the clock (summer or standard time, the day and which way),
  when the clock last synchronised with Home Assistant, Unix time, and the moon (how much of it is lit, whether it
  waxes or wanes, the day it is next full or new). A card with room between its name and its value shows the fact as a
  picture there: the year's weeks, its months, the day among its days, the leap cycle, the moon's disc.
- **Where things stand.** Wide glass with room for everything holds one page: the time and the bars at the left, the
  facts at the right. Elsewhere the page is paged with the pager every page shares (`page_bar.h`), and a swipe turns
  it too: the time (with the bars beside or under it where they fit), the bars, then the facts, as many rows as a page
  holds, each page filling the glass. `clock_page::plan` decides, `tests/test_clock_page.cpp` holds it.
- **Its figures** come from the time alone (`clock_page.h`): the calendar, the moon from its mean cycle (good to a few
  hours), and the next change of the clock from the screen's own time zone, which Home Assistant gives it with the
  time. When it last synchronised is `runtime_tiles::time_synced_ms`, set on every time sync in `packages/core.yaml`.
- **Its sizes and colours.** Only the board's own fonts: the largest digit step the time fits in, never a size of its
  own. The card's roles from `theme.h`, Home Assistant's orange for the accent and green for a clock in sync, and
  `CLOCK_GOLD` for the moon's light.
- **It moves on by itself.** The seconds and their scale change in place every second (every minute on a still glass);
  a new minute builds the page again on the page it was on.
- Its texts are `screen.clock_page` in the translations. Its design was drawn first in
  `tools/render/clock_detail_study.py`, and `tools/render/run.py --only clock` renders the real page of a board.

## Adding a face

1. Draw it first in the study, `tools/render/clock_study.py` and `.h`, on every board shape, light and dark.
2. Write it as `face_<name>` in `module_clock_faces.cpp`, add it to `Face` in `module_clock_faces.h`, to `face_of` and
   to `draw_face`.
3. For a tile: add its key to `displays` in `catalogue/screen.yaml` with `screen: {feature: clock_library, else: ...}`,
   run `tools/generate_catalogue.py` and `tools/generate_page_rules.py`, and add it to `DISPLAYS` in
   `web/src/model/layout.ts`. The editor shows the firmware's own drawing of the tile, so it needs nothing more.
4. For the screensaver: add it to `LIBRARY_FACES` in `screen_manager/app/screen_saver.py` and in
   `web/src/model/clock-faces.ts`.
5. Give it its name in every language: `editor.tile.display`, `editor.displays`, `addon.screen.saver.faces` and
   `editor.screen_settings.screensaver.faces`.
