# Icons: the fixed set and a screen's own

Every screen carries a fixed set of Material Design icons, compiled into its firmware (`screen_manager/app/tile_icons.py`,
written into `packages/core.yaml` by `tools/generate_icons.py`). A screen with more than 4 MB of flash can take more,
chosen per screen in the editor: Screen settings, Icons, up to 500 icons in all.

## What it costs

An icon is a bitmap in the firmware, once for each font that carries it, so it costs more on a sharper screen. The fonts
are sized by the glass's density. One hundred extra icons, in the three fonts below, take about 95 KB on a Guition 4848S040
and more than 250 KB on a Tab5. A board with 4 MB of flash is close to its budget (docs/RELEASING.md, step 2), so it has no room for its own icons and shows a sentence instead of the list.

500 is a limit of its own choice, so the flash stays free for what comes next: it fits every board with 8 MB or more. The
fixed set counts towards it (`tile_icons.MOST_ICONS`, `tile_icons.room()`).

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
own icon, the one a tile shows without a choice (`DEFAULTS`), also goes into the big font of a full-page card
(`BIG_GLYPHS`, made from `DEFAULTS` and a few more).

Then `tools/generate_icons.py` writes what follows from the list, and `--check` fails while any of it is out of date
(`tools/check.sh` runs it):

- `packages/core.yaml`: the glyphs of every board's icon fonts (the card font as the anchor `&tile_icons`, the smaller
  sizes reusing it, the big font its own `&tile_icons_big`);
- `components/smart_display/tile_icon_names.h`: the firmware's table of names, by which a Home Assistant action (an
  alert's `icon: doorbell`) names an icon;
- `web/src/assets/tile-icons.woff` and `web/src/model/icon-ink.json`: the editor's font of the set and each glyph's ink,
  so its mockup draws and sizes the icon as the screen does;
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
  `web/src/assets/tile-icons.woff`, `web/src/model/icon-ink.json`
- `tests/fixtures/tile-icons.json`, when a domain's own icon or a built-in tile's changed
- the editor's build, `screen_manager/app/static`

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
and attaches. It gets a `font:` part that extends the three fonts carrying the whole fixed set:

```yaml
font:
  - id: !extend materialdesign_icons
    glyphs: &own_icons
      - "\U000F04CF" # star-circle
  - id: !extend materialdesign_icons_mini
    glyphs: *own_icons
  - id: !extend watch_icon
    glyphs: *own_icons
```

A screen without icons of its own has no such part and builds as it always did. The big font of a full-page card keeps
its short list: a card falls back to the regular icon size there, as it does for any chosen icon.

Four things to keep in mind when you change this:

- ESPHome stops at a glyph it finds twice in a font, so an icon of the fixed set must never be in the file. The list is
  taken against the set whenever it is written, and the file is written again right before every build
  (`ScreenIcons.before_build`), because a release can move an icon into the set.
- A board's own packages can add icons to these fonts too: a board with sound brings a call's keys in
  `packages/features/audio-player.yaml`, to the card font and the small one. `tools/generate_board_shapes.py` reads
  them into `boards.json` (`added_icons`, per font), and the file leaves such an icon out of the fonts that already
  have it and adds it to the others, so the screen can still use it everywhere. A package that extends one of the
  three fonts needs nothing more: the generator finds it, and `tests/test_screen_icons.py` holds the two together.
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
