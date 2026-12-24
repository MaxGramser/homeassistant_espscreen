# Icons: the fixed set and a screen's own

Every screen carries a fixed set of Material Design icons, compiled into its firmware (`screen_manager/app/tile_icons.py`,
written into `packages/core.yaml` by `tools/generate_icons.py`). A screen with more than 4 MB of flash can take more,
chosen per screen in the editor: Screen settings, Icons, up to 500 icons in all.

## What it costs

An icon is a bitmap in the firmware, once for each font that carries it, so it costs more on a sharper screen. The fonts
are sized by the glass's density. One hundred extra icons, in the three fonts below, take about 85 KB on a Guition 4848S040,
and one drawn large about 1.2 KB more. A board with 4 MB of flash is close to its budget (docs/RELEASING.md, step 2), so it has no room for its own icons and shows a sentence instead of the list.

500 is a limit of its own choice, so the flash stays free for what comes next: it fits every board with 8 MB or more. The
fixed set counts towards it (`tile_icons.MOST_ICONS`, `tile_icons.room()`).

## The large size

The big icon font (`materialdesign_icons_big`, 64 px at 170 dpi) draws a large icon: on a button set to one (docs/BUTTON.md),
on a card that fills its page, on the round key of a lock's card, in a player without a cover. It holds two lots:

- **What the firmware draws large by itself**, in every build (`BIG_GLYPHS`): the domains' own icons, the weather, and what
  comes over any page (a call, a camera's privacy screen).
- **What this screen's own pages show large**, on a board with more than 4 MB of flash. Nobody picks those: right before
  each build the app reads the saved layout (`screen_manager/app/large_icons.py`) and names the icon of every button and
  every larger tile, in all the states its entity has, the keys that grow with such a tile, and what the card behind a
  tile draws large, also behind a small one (a lock's states, a script's stop, what a player's library shows for an album
  without a cover). At most 96, those a person set to large first.

They travel as the substitution `LARGE_ICONS` in the screen's plugins file, which the font's list in `packages/core.yaml`
ends with. It is a substitution, not an `!extend`, because a package from before it reads past a name it does not know,
where ESPHome would stop at a glyph it finds twice.

**The firmware asks before it draws large.** `large_icon_face` (`icon_centre_lvgl.h`) gives the big font only for an icon
it has; any other icon keeps its usual size, so a list that is behind the layout is never an empty box.
`tests/test_large_icons.py` fails when a source takes the font another way.

An icon someone sets to large after the last build therefore stands in its usual size until the next one, whatever that
build is for. The editor says so beside the choice and on the Icons page, whose Build button brings it now
(`ScreenIcons.large_waiting`). A firmware that works this way says `large_icons` in its hello; one from before 0.79.0 had
every icon large, and nothing is said about it.

**Why not all of them.** On a board with an RGB panel or an ESP32-P4 the firmware runs from PSRAM
(`execute_from_psram`): ESP-IDF copies all code and all fixed data there at boot, so a panel keeps its picture while the
flash is written. Everything compiled in costs PSRAM there for as long as the screen is on, used or not, and that is the
room pictures, cameras and sound need. Firmware 0.78.0 gave every such board the rest of the set large, through a package:
382 KB at 170 dpi (the 4-inch Guition), 618 KB at 217 dpi, 1,132 KB on the Tab5, and a photo of 1024 x 600 no longer
fitted on a board with 8 MB (GitHub #615). `tools/check_packages.py` fails on a package that extends the big font. The rule
for anything new: a font, a table or a picture that only some screens show comes with the build of the screens that show it.

## An icon in the fixed set

The set is one list, `screen_manager/app/tile_icons.py`, and everything else is written from it. An icon goes into one
of its three parts by what it is for:

- `GROUPS`: an icon the editor's picker offers, with its group and an English label. Its label is also a text of the
  editor: a key under `addon.icons.names` in `screen_manager/translations/en.json`, named by `tile_icons.label_key`
  (docs/TRANSLATING.md).
- `FIXED`: an icon the firmware draws by itself (a key, a state, the weather), which the picker does not offer.
- `HA_DEFAULTS`: one of Home Assistant's own default icons for a domain, so a tile shows the icon Home Assistant
  shows (AGENTS.md, "Home Assistant is the reference"). Read the name from Home Assistant's `icons.json` of that domain.

The name and the codepoint are the font's: `fonts/materialdesignicons-webfont.ttf` is the font every board is built
from, and the generator refuses a name whose codepoint is not the font's, or a codepoint the set has twice. A domain's
own icon, the one a tile shows without a choice (`DEFAULTS`), also goes into the big font (`BIG_GLYPHS`, made from
`DEFAULTS` and a few more).

Then `tools/generate_icons.py` writes what follows from the list, and `--check` fails while any of it is out of date
(`tools/check.sh` runs it):

- `packages/core.yaml`: the glyphs of every board's icon fonts (the card font as the anchor `&tile_icons`, the smaller
  sizes reusing it, the big font its own `&tile_icons_big`);
- `components/smart_display/tile_icon_names.h`: the firmware's table of names, by which a Home Assistant action (an
  alert's `icon: doorbell`) names an icon;
- `web/src/assets/tile-icons.woff`: the editor's font of the set, for its lists and pickers (a card on a page is the
  firmware's own drawing);
- `screen_manager/app/mdi_icons.json` and `web/src/assets/mdi-all.woff`: every icon of the font, for a screen's own
  icons; they change only with the font.

`tests/test_tile_icons.py` holds the set to the fonts of every board (each glyph once, every icon font carrying it, the
big font its subset) and every icon the firmware draws by its codepoint to the set; when a domain's own icon or a
built-in tile's changed it also asks for `tests/fixtures/tile-icons.json`, which the editor's preview reads the firmware's cards against. The
editor's font is part of its build, so run `cd web && npm test && npm run build` and commit `screen_manager/app/static`
with it.

What it costs: every board carries the whole set, in each font, so an icon costs flash on every screen, the 4 MB boards
too (above, "What it costs"); their budget is the firmware check's at a release (docs/RELEASING.md, "Flash budget of the
CYD and every 4 MB board"), and an icon that a few screens want is better one of their own. The set also counts towards
`tile_icons.MOST_ICONS`: each icon in it is one fewer a screen may choose of its own (`tile_icons.room()`).

The places an icon in the set touches:

- `screen_manager/app/tile_icons.py` (`GROUPS`, `FIXED` or `HA_DEFAULTS`; `DEFAULTS` and `BIG_GLYPHS` for a domain's own)
- `screen_manager/translations/en.json` (`addon.icons.names` for a pickable icon, and its group's under
  `addon.icons.groups` when the group is new)
- what `tools/generate_icons.py` writes: `packages/core.yaml`, `components/smart_display/tile_icon_names.h`,
  `web/src/assets/tile-icons.woff`
- `tests/fixtures/tile-icons.json`, when a domain's own icon or a built-in tile's changed
- the editor's build, `screen_manager/app/static`

## An icon in its circle

A card's icon stands in a circle, and the screen decides two things about it there (`center_icon` in
`components/smart_display/icon_centre_lvgl.h`). Where the corners of the icon's ink reach past 78 % of the circle, it
takes the keys' smaller icon face instead (an air conditioner fills its whole box, a thermometer does not). And it
stands on the middle of its ink, not of its letter box: LVGL centres the label in the circle and `center_icon` moves it
by the middle of the ink, so the ink's left edge stands at half the circle less half the ink (a play triangle a sixth
of its width to the right, as every player shows it).

The ink is the glyph's box as ESPHome built it into the firmware, and nothing else gives that box: FreeType hints the
Material Design Icons font by itself (the font brings no instructions), a font of 1 or 2 bits a pixel sets fewer
pixels than one of 4, and since ESPHome 2026.11 a glyph is cropped to the pixels it sets. The box around the glyph's
outline is a pixel or two apart from it for a third or more of the icons on every board. The editor works none of this
out: the cards it shows are the firmware's own drawing, built with the same fonts (docs/EMULATOR_ARCHITECTURE.md, "The
page editor's own cards"). A test that needs a glyph's box asks ESPHome's own `glyph_to_glyphinfo` for it, at the
add-on's version, because another version builds some boxes a pixel apart.

A button's key has no circle: its icon stands in a square of twice its font's size (`icon_box` in `button_view.cpp`), in
which no glyph steps down, so every button's icon has one size (docs/BUTTON.md). `tests/test_icon_glyphs.py` holds that
for the fixed set and the widest icons of the font at every board's icon fonts.

## An icon in a text

The text fonts carry letters and no pictures, so an emoji in a text (a birthdays calendar writes "🎂 Anna") was an empty
box on the screen. Two rules now hold for every text the add-on sends a screen to show:

1. A known emoji becomes an icon of the fixed set.
2. A character the screen cannot draw and that no icon stands for is left out, with the space it leaves.

No font and no glyph was added for it. The parts:

- **The firmware draws.** `components/smart_display/text_icons.h` hangs an icon font behind each of the five text fonts
  as LVGL's own `fallback`, once at boot and the same for every board (`text_icons::bind` in the boot lambda of
  `packages/core.yaml`). LVGL asks the fallback for a character the text font lacks, and ESPHome's font engine draws
  the glyph of the font that had it, on the text's own baseline. Each text font gets the tallest of the three icon
  fonts that carry the whole set (`materialdesign_icons`, `materialdesign_icons_mini`, `watch_icon`) that is not
  taller than its line, so an icon never reaches out of its line. LVGL has no offset for a fallback's glyphs: the icon
  stands where the icon font's own metrics put it, which is on the baseline with its top about at the height of a
  capital. `tests/test_text_icons.cpp` holds the choice.
- **The screen says so.** A firmware that does this says `text_icons`, in its Screen features sensor
  (`settings_screen::features`) and in its hello's features, which is what the add-on reads while the screen is
  connected (`core.draws_text_icons`).
- **The add-on does the mapping.** `screen_manager/app/drawn_text.py` holds the one table, `EMOJI`: an emoji and the
  name of the icon that stands for it. `core.words` writes that icon's own character (its codepoint, U+F0000 and up)
  in place of the emoji when the screen being written for says `text_icons` and carries the icon
  (`tile_icons.carried`), and leaves the emoji out otherwise. An older firmware therefore gets the text without the
  emoji, and nothing else changes for it. The hearts the fonts lack become the heart they have.
- **Every icon of the table is in the fixed set**, which every board carries, so a text reads the same on a board with
  4 MB as on any other (`tests/test_drawn_text.py`). Four icons joined the set for it (a cake, a gift, a party popper
  and a star, under `FIXED`), which is their bitmaps in the icon fonts of every board. A firmware that says
  `text_icons` carries the set as it was when it was built, so an icon that joins the set later for the table is sent
  only to a firmware that has it: give that a word of its own beside `text_icons`, or the older firmware draws a box.

The table is small on purpose: the emoji people write in calendar titles and in names. To add one, add the emoji to
the line of its icon in `EMOJI`, and pick an icon of the fixed set.

What it does not reach: a word the screen sends back to Home Assistant (docs/RESPONSIVE.md, "Fonts"), the titles in a
player's library, a speaker's name, a plugin's own texts, and a text Home Assistant sends the screen itself (an
alert's title from an automation). The editor's mock-up draws a name as the browser does, with the emoji; the firmware
preview draws it as a screen does.

`tools/render/run.py --only emoji` renders a calendar and plain tiles with such titles on a board, for a look at where
the icons stand.

The places a change of this touches: `drawn_text.py` (`EMOJI`), `text_icons.h`, the boot lambda and the hello in
`packages/core.yaml`, `settings_screen::features`, `tests/test_drawn_text.py`, `tests/test_text_icons.cpp`.

## How a chosen icon reaches the screen

Icons are in the firmware, so a change means a build. Three lists per screen (`screen_manager/app/screen_icons.py`, in
`screen_icons.json` in the app's data):

| List | What it says |
|---|---|
| `chosen` | What the person picked. Changes at once. |
| `written` | What the screen's plugins file says, so what its next build brings. |
| `built` | What went onto the screen. What a screen is sent follows this. |

The editor says which is which: a chosen icon that is not on the glass yet waits for a build, and the page has the one
button that does it. A screen shows a chosen icon that it does not have yet as its automatic icon, so nothing is ever
blank. Save, the tile and the layout do not depend on a build.

The icons travel in the screen's plugins file, `<name>.plugins.yaml` (docs/PLUGINS.md), the file this app already writes
and attaches. It gets a `font:` part that extends the three fonts carrying the whole fixed set, and the icons of its pages
that are drawn large (above, "The large size"):

```yaml
font:
  - id: !extend materialdesign_icons
    glyphs: &own_icons
      - "\U000F04CF" # star-circle
  - id: !extend materialdesign_icons_mini
    glyphs: *own_icons
  - id: !extend watch_icon
    glyphs: *own_icons
substitutions:
  LARGE_ICONS: "\U000F0502\U000F04CF"
```

A screen without icons of its own has no `font:` part, and one that shows nothing large no `substitutions:`.

Four things to keep in mind when you change this:

- ESPHome stops at a glyph it finds twice in a font, so an icon of the fixed set must never be in the file. The list is
  taken against the set whenever it is written, and the file is written again right before every build
  (`ScreenIcons.before_build`), because a release can move an icon into the set.
- A board's own packages can add icons to these fonts too: a board with sound brings a call's keys in
  `packages/features/audio-player.yaml`, to the card font and the small one. `tools/generate_board_shapes.py` reads
  them into `boards.json` (`added_icons`, per font), and the file leaves such an icon out of the fonts that already
  have it and adds it to the others, so the screen can still use it everywhere. A package that extends one of these
  fonts needs nothing more: the generator finds it, and `tests/test_screen_icons.py` holds the two together.
- The three font ids in `screen_icons.FONTS` are part of a file that lives on people's machines. Don't rename them.
  `tests/test_screen_icons.py` checks they exist.
- A build that fails puts the file back to `built`, so a later update of that screen does not fail on the same list.

The build itself is a build of kind `icons` in the one line (docs/BUILDS.md). **Put on every screen** copies the list to
every screen with room and builds those that differ, as one round: a build that fails ends the ones that still wait, and
a screen that is off keeps its list chosen for later.

A screen built from its own YAML gets the file and the line to add, as for plugins, and that counts as on the screen.

## The editor

`web/src/stores/screenIcons.ts` asks the add-on for the open screen's lists. `web/src/components/ScreenIconsPanel.vue` is
the page (`#/screens/<id>/icons`). The picker of a tile lists the screen's own icons first, then the set, then what every
screen carries beyond the set's groups, on a screen with room for icons of its own.

The list of all icons is `screen_manager/app/mdi_icons.json`, written by `tools/generate_icons.py`, and the page's font is
`web/src/assets/mdi-all.woff`, a fallback behind the set's own font that a browser downloads only for an icon the set lacks.

The firmware preview in the editor uses the fonts it was built with, so it shows a screen's own icon as the automatic
icon, also after the build. The icon picker and the screen itself are right. Alerts that Home Assistant sends keep to the
fixed set, because the firmware looks those up in a table of its own (`tile_icon_names.h`).
