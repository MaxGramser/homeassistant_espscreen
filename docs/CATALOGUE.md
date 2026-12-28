# The tile catalogue

What a tile of each entity type can do lives in one place: `catalogue/`, one YAML file per type. The add-on, the
editor and the screen firmware all read it, so a rule is written once and cannot drift apart between them. Home
Assistant's own facts (feature flags, which action needs which flag) are read from Home Assistant's source code, never
copied by hand.

## How it fits together

```
catalogue/<type>.yaml       our options for one entity type: controls, displays, the small slider, taps, guards
catalogue/_tile.yaml        what every tile has: its taps, its named sizes, the hours a graph shows, the attributes it sends
catalogue/_ha.json          Home Assistant's facts for every type we have, read from its source (tools/read_ha_source.py)
catalogue/_remote_commands.json  the commands a remote of each integration takes (tools/read_remote_commands.py)
        |
        |  tools/generate_catalogue.py (checks everything, then writes)
        v
screen_manager/app/catalogue.json        read by screen_manager/app/catalogue.py (the add-on)
web/src/model/catalogue.json             read by web/src/model/catalogue.ts (the editor)
components/smart_display/tile_catalogue.h  the firmware: the types it draws, their controls, Home Assistant's flags by name
screen_manager/app/remote_commands.json  the add-on: the commands it offers in Send command, per integration
screen_manager/app/state_colours.json    the add-on: Home Assistant's state colours as theme.h names them, for the top bar
```

At run time the add-on does not guess what a device can do. It asks the user's Home Assistant: the actions Home
Assistant lists for that entity (`get_services_for_target`), the fields of those actions, the entity's
`supported_features`, its attributes and its history. The catalogue only says what each of our options needs, in Home
Assistant's own terms, and the add-on matches the two.

Three questions are answered by the catalogue, the same way in Python and TypeScript:

1. **What may be chosen for an entity** (`offers`): the options of its type whose `needs` the entity meets. The editor
   shows only these.
2. **What a card of a given size draws** (`resolve_controls`): the chosen control or the type's default, and on a card
   one row high what fits there (`one_row`). A control with `room` stays whole on any card, a card of one cell
   included where it was chosen: the screen lays it out by the room it has, and a screen whose hello lacks `room`'s
   feature gets what it always got (`roomless`: the `one_row` part, nothing on a card of one cell).
3. **What a screen gets** (`drawn_controls`): what that entity can draw (`fallback`) on that screen (`screen`, what the
   screen's firmware says it draws).

`tests/fixtures/catalogue-conformance.json` holds cases the add-on and the editor must answer alike;
`tests/test_catalogue.py` and `web/tests/catalogue.spec.ts` run them.

Code that tests an entity's `supported_features` names the bit as Home Assistant's source does, never by its number:
`tile_catalogue::cover::SET_TILT_POSITION` in the firmware, `catalogue.bits('cover', 'SET_TILT_POSITION')` in the
add-on and `bits('cover', 'SET_TILT_POSITION')` from `model/catalogue.ts` in the editor. `tests/test_feature_bits.py`
fails where shared code compares `supported_features` with a number or defines a feature constant as one. A bit the
catalogue lacks comes from Home Assistant's source through `catalogue/_ha.json`, never from a constant of our own.

A choice that comes with a list needs both, as Home Assistant's own cards ask: the flag and a list with something in
it. An integration may keep sending a list for a feature the device lacks or that is switched off (a ducted air
conditioner without louvres that still lists `swing_modes`), and a list alone then draws a control Home Assistant does
not show. The thermostat's card follows this for its preset row (`PRESET_MODE` and `preset_modes`, where HVAC modes occupy the mode keys, or on the mode keys and mode bar when the thermostat has fewer than two active HVAC modes), its fan row (`FAN_MODE` and `fan_modes`) and its swing row (`SWING_MODE` and `swing_modes`), in `tile_controls::climate_rows` and `tile_controls::climate_uses_presets`; its HVAC mode keys follow `hvac_modes` alone, which has no flag in Home Assistant. `tests/test_tile_controls.cpp` holds the case.

Such a row keeps every choice of its list, in the integration's own order: Home Assistant sorts a thermostat's modes,
never its fan or swing modes (an ESPHome device lists its fan modes in ESPHome's fixed order, then its own, so "Auto,
Low, High, Middle, Turbo" is what Home Assistant shows too). Up to six choices stand as segments. A row with more (a fan
with nine speeds) is one key with the row's name and the choice it is on, and a tap opens every choice as a list in
the select card's rows (`render_choice_list`), as Home Assistant's dialog puts them in a menu. The key and the list are
named as Home Assistant names the attribute (Fan mode, Swing mode, Mode, Operation mode). The add-on sends such a list
whole, up to the 64 choices a row reads (`CLIMATE_ROW_MOST`) and the 512 bytes a screen keeps of one list
(`ROW_LISTS` in `core/messages.py`, `tests/test_climate_rows.py`); any other list attribute stops at eight.

A select's card lists its options in Home Assistant's words, as its dialog does, and a tap still sends the option
itself. The add-on sends the words beside the options as
`x.ol`, one per option in their order (`option_words` in `ha_catalogue.py`), only when at least one option has a word
of its own; a screen without them, or with a list of another length, lists the options (`render_select_detail`).
`tests/test_state_words.py` holds the case.

Three other lists go with a flag the same way, and the screen keeps such a list only with its flag
(`tile_controls::list_supported`, asked where the attributes arrive in `receive_tile.h`), so no tile, row or card
offers it: a humidifier's `available_modes` with `MODES`, a water heater's `operation_list` with `OPERATION_MODE`, a vacuum's `fan_speed_list` with `FAN_SPEED` (the add-on's
suction row in `vacuum_extras` asks the same flag) and a remote's `activity_list` with `ACTIVITY`. A list without a
flag of its own, such as a select's `options`, is always kept.

The thermostat's card follows the flags for its two other parts as well. Its power key (in the card's top bar, and the
circle of its tile) exists only while it can do something, decided once in `tile_controls::climate_power`: while the
device runs it calls `climate.turn_off` with `TURN_OFF`, else sets the mode `off` where `hvac_modes` lists it; while it
is off it calls `climate.turn_on`, which needs `TURN_ON`, else sets its mode where `hvac_modes` lists `off` and one mode
(`tile_controls::only_mode`: a single mode has no key on the tile or the card, so nothing else would start it). Home
Assistant refuses both actions without their flag (its service registration names them as required features). The card's
box with the temperature between - and + is there only with `TARGET_TEMPERATURE` or `TARGET_TEMPERATURE_RANGE`
(`tile_controls::climate_setpoint`); without either the line under the name says what the device does and the
temperature it measures, and the modes and rows close up (`climate_card::layout` without its box). A humidifier's on and
off and its humidity have no flag.

A water heater is a thermostat in degrees (`tile_controls::degrees`): its operation mode is its state, and its tile says
the parts its tile chose. Its flags are its own bits, not a thermostat's of the same name. Its power key sets the mode
`off` where `operation_list` has it, as Home Assistant's dialog does, else calls `water_heater.turn_off` with `ON_OFF`;
while it is off it sets the one mode beside `off` where there is one, whatever its flags (ESPHome reports no `ON_OFF`
for a heater without `is_on`, and its `turn_on` leaves the mode at `off`), else it calls `water_heater.turn_on`, which
needs `ON_OFF`. Its modes stand in the order of Home Assistant's dialog, its `away_mode` is a row with `AWAY_MODE`, and
an integration's own modes are a row of words, as a humidifier's (`tile_controls::named_modes`). What asks for anything
with a thermostat's parts asks `tile_controls::thermostat`, and in the editor `isDegrees` (`model/tile-text.ts`), never
a list of types of its own.

## The files are the list of types

A type exists in the add-on, the editor and the firmware only when it has a file in `catalogue/`. Home Assistant has
many more (valve, siren, lawn mower): none of them appears until someone adds its file, and that
comes after the firmware can draw it. `tools/read_ha_source.py` reads Home Assistant's facts only for types that have a
file; it never adds one.

## The keys of a type's file

```yaml
domain: climate               # the file's name without .yaml
firmware: 0.19.0              # the first firmware that draws this type; required for every type added after 0.4.32
memory: {bytes: 700, extras: true}   # what one tile of it keeps in a screen's memory, measured; required (see "memory")
displays:                     # the faces a tile of this type may have, in the order the editor offers them
  standard: {}
  forecast:
    needs: {features: [FORECAST_DAILY]}   # what the entity must have (see "needs")
    wide: true                            # only on a card of two columns or more
    column: true                          # drawn in a page's widget column too (docs/PAGES.md); the first face always
                                          # stands there, in the column's own words
controls:                     # direct controls on a card; the first is the default on a card of more than one column
  setpoint:
    needs: {actions: [climate.set_temperature], features: [TARGET_TEMPERATURE, TARGET_TEMPERATURE_RANGE]}
    range:                                # a variant: when it holds, the screen needs more
      when: {features: [TARGET_TEMPERATURE_RANGE], unless: {features: [TARGET_TEMPERATURE]}}
      screen: {feature: climate_range, else: none}
    fallback: none                        # what is drawn when the entity lacks the features
  setpoint_mode:
    of: [setpoint, mode]                  # a pair: offered when both parts are; drawn as the part that is left
    rows: 2                               # needs a card two rows high
    screen: {firmware: 0.3.1}             # a hard requirement: the add-on asks for this firmware first
    one_row: setpoint                     # what a card one row high draws instead
    room: {feature: cover_rows}           # a screen with this feature lays the control out by its card's room (cover_tile.h)
grow: [setpoint_mode]         # what a tile that grows suggests first, the richest first (see "A tile that grows")
showcase: graph               # the face the library shows it in from two cells up (see "The library's tiles")
beside: glow                  # a second face the library shows beside the usual tiles (see "The library's tiles")
shelf: wide                   # the size the library's shelf shows it at: single, wide or square (see "The library's tiles")
inline:                       # the small slider beside the name
  control: brightness         # which of the type's controls it is: the screen and the editor draw that control's slider
  needs: {actions: [{action: light.turn_on, field: brightness_pct}]}
toggle: {actions: [lock.lock]}   # what On / off as a tap needs; without this key: <domain>.toggle listed by Home Assistant
taps: [run]                   # taps of this type beyond every tile's
guards: [confirm, lock_only]  # a lock's guard choices
tilt_open: ['100', '50']      # where a cover's slats stand open, the first the default (Home Assistant's rule)
drawn: {cover_kind: [...], closes: [...], cover_look: [...], fabric: [...], sides: {curtain: [sides, left, right], ...}}
                              # how a cover is drawn, the first of each the default and never stored; the sides each kind has (docs/COVERS.md)
send_after: ['off', '4', ...]  # the code lengths an alarm may send itself after, the first the default (Events, Alarm; docs/ALARM_PANEL.md)
picture: {fit: [...], overlay: [...], refresh: [...]}   # how a live picture sits on its tile
map: {framing: [...], distance: [...], ...}             # a map card's choices, the first of each the default; needs the map display (docs/MAP.md)
energy: {flow: [dots, lines]}  # the energy card's choices (screen.yaml only), the first the default (docs/ENERGY.md)
keypad:                       # a remote's card: per integration, the command each key sends
  apple_tv: {up: up, down: down, left: left, right: right, ok: select, back: menu, ...}
key: false                    # may not stand as a key under the bedside clock
attributes: [min_humidity, mode]   # attributes of its entity it sends the screen beside every tile's (see "attributes")
favorite:                     # what a favourite sets as it starts, each where the player meets its needs; needs the favorite display
  shuffle: {needs: {actions: [media_player.shuffle_set]}}
```

A type's `grow` names only its own controls, and its `showcase` and `beside` only one of its own displays. A control may also say `sizes: {full: false}` (not on a full-page card), and the keys of an option are `needs`,
`screen`, `sizes`, `wide`, `column`, `rows`, `of`, `one_row`, `fallback`, `range` and `room`; the small slider's are `control`, one of
the type's own controls, and `needs`; `tools/generate_catalogue.py` refuses any other key (`TOP`, `OPTION`, `INLINE`).

In the firmware a type is a name, not a text: the generator writes `enum class Domain` with one name per type, and
`t.domain() == Domain::COVER` is how code asks what a tile shows. An action of the type is `t.service("toggle")`. A
misspelt or missing type is a compile error, where a text would never have matched.

Which controls a type has and which of them its small slider is reach the firmware as two tables in
`tile_catalogue.h` (`CONTROLS`, `INLINE`): `tile_controls::panel_available` draws a panel only for a control of the
tile's own type (`has_control`) and adds what the entity must be able to do (a flag, a list of modes), the switch of a
toggle panel asks the same table, and `inline_kind` reads the small slider from it. `tests/test_catalogue_controls.cpp`
runs every type against every control and fails where the firmware draws a control its file does not name. The editor asks
`controlKeys` and `inlineKind` in `model/catalogue.ts` (`inlineControlKind` in `model/layout.ts`), held to the files by
`web/tests/catalogue.spec.ts`. A `keypad` has up, down, left, right and OK for every integration it names and the other
keys (`back`, `home`, `play`, `volume_up`, `volume_down`, `mute`) where the remote has them, and every command must be
one `catalogue/_remote_commands.json` lists for that integration.

**`memory`**, required in every type's file (firmware 0.34.0+): what one tile of the type keeps in the memory inside a
screen's chip, in bytes, measured on a board with PSRAM, and whether it keeps a block of extras (a forecast, a
thermostat's modes, a player's sources). It is the type's price in the screen's memory budget: the firmware, the add-on
and the editor all count a layout with it (docs/TILE_MEMORY.md says how to measure it and how a board without PSRAM adds
the tile itself and its extras). `catalogue/_tile.yaml` says what a tile's own choices add (`memory: {action, line}`).
`tools/generate_catalogue.py` refuses a type without it, so a new type cannot leave the budget guessing.
`catalogue/screen.yaml` may also give one of the screen's own cards a price of its own (`cards: {energy: {bytes,
extras}}`), counted by its entity (`screen.energy`) before the type's: the energy card keeps far more than a clock.

**`attributes`**, what a tile of the type sends the screen of its entity's attributes beside every tile's
(`catalogue/_tile.yaml` `attributes`): Home Assistant's names, each once and none every tile sends already. A group
`{names: [...], screen: {feature: weather_week}}` goes only to a screen whose hello names that feature (a weather's
week). `core.state_message` sends what `catalogue.attributes` lists and nothing else; `tests/test_catalogue.py`
(`Attributes`) holds the messages to `tests/fixtures/state-messages.json`, what the add-on sent before the lists moved
here.

**`needs`**, what an entity must have:

- `actions`: any one of these actions listed by Home Assistant for the entity, optionally with a `field` Home Assistant
  offers for it.
- `features`: any one of these flags, checked where Home Assistant reports the entity's features. An entity that
  reports none (one that is unavailable) keeps what it may have.
- `attributes`: attributes that must be present.
- `history: line`: a history of numbers (a status sensor has none).
- `unless`: holds when this does not.
- `device`: what the entity's device must hold beside it, as ESP Screen Manager finds it there: `map` (an image or
  camera entity of the robot's map) or `routines` (buttons that run something). Checked by the add-on alone
  (`catalogue.device_holds`), so it never reaches the screen; an option made `of` others needs what each of them needs.

A variant's `when` is stricter than `needs`: it only holds on features Home Assistant does report.

**`screen`**, what a screen must have: `firmware` (a version), `feature` (a name in the list its hello message sends),
`pictures` (a board that draws pictures). With `else`, an older screen gets the `else` instead and nothing waits. Without
`else`, the requirement is hard: the add-on asks for a firmware update before it sends a layout that uses the option.

Every action and every feature a file names must be one Home Assistant has for that type (`catalogue/_ha.json`), every
control needs its words in the translations (`addon.labels.controls.<type>.<key>`), and every option another one names
must exist. `tools/generate_catalogue.py` stops on anything else.

## A tile that grows

When someone drags a tile's edge to make it larger, the editor gives it the controls its new room has space for, and a
tip beside the tile lists every set that fits there, so the user keeps it, picks another or chooses none. Nothing new
reaches the screen: the editor writes the chosen set into the tile's `controls`, and the add-on and the firmware treat it
as any other choice.

Which set comes first follows the type's `grow` list, then its `controls` in their order:

- The suggestion is the first set the new size offers (it fits, the screen draws it for this entity, Home Assistant
  offers it, the save takes it) that keeps the set chosen for the tile. A blind whose keys were chosen gets keys and
  slats, one that kept its type's default gets the position and the slats.
- A tile that shrinks keeps what it has; a card one row high still draws what fits there (`one_row`).
- A face without controls (a watch, a small slider, a map) keeps its face and gets no suggestion.
- The tip lists the same sets the inspector's Controls offers, richest first, and "Don't show again" hides only the tip,
  in that browser.

`web/src/model/tile-options.ts` (`controlSets`, `growthOf`) holds the rule, `resizeTile` in `web/src/editor/tiles.ts`
writes the suggestion with the new size as one step of undo, and `web/src/components/GrowTip.vue` is the tip.

## The library's tiles

The library (docs/PAGES.md, "The library") knows every entity as the tiles it can be, at up to three
sizes, each as rich as the screen draws it there:

- From two cells up a tile takes the face its type names in `showcase` (a sensor's curve, a player's album cover, a
  camera's live picture), where the inspector would offer it for this entity on this board and the save takes it.
- Of the control sets that fit the size, it takes the one with the most parts (a thermostat's temperature with its
  modes, a light's brightness with its presets), the type's `grow` order deciding between equals.
- The shelf shows one tile an entity, at the size its type names in `shelf`: a row of two for a type whose tile needs
  the room for a control or a picture (a light's slider, a thermostat's setpoint, a player's cover, a camera's
  picture). A type without `shelf` stands at the size its tile starts at, one cell for most (a sensor, a switch, a
  scene), and one row high where it can be. Two rows of two is a size to choose, never the shelf's own: a home has
  hundreds of sensors, and a shelf of curves and covers reads as none. On a screen that has no such size the entity
  stands at the largest it takes under it.
- A type without `showcase` keeps its usual face.
- A type with `beside` (a light: filled with its light; the weather: the sky outside, docs/SCENES.md) shows that face too in the card with all sizes,
  at each of them, on a screen that draws it. The shelf's one tile stays the usual one.

`web/src/editor/library-tiles.ts` holds the rule. It only chooses among what the catalogue and the add-on's rules
already offer, so it adds no capability of its own.

## Adding an entity type

1. **The firmware first**: how a tile and its card draw the type (`components/smart_display`), with tests. A card
   says what a thing is and never asks which glass it is on: read docs/GLASS_KINDS.md, "Rules for a card", and
   docs/PAPER.md, "The rule for whoever makes a control", before the first line of it.
2. **The editor**: nothing to draw. The editor shows the firmware's own drawing of every card, cut from its firmware
   preview (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards"), so a new type looks right there as soon
   as the firmware draws it.
3. **Home Assistant's facts**: make sure `catalogue/_ha.json` has the type (see below).
4. **The file**: `catalogue/<type>.yaml` with `firmware:` set to the firmware that first draws it (the next shared
   number, which `tools/affected_boards.py` prints), its displays and controls, its `memory` (an example state in
   `tools/tile_memory_examples.json`, the estimate of `python tools/estimate_tile_memory.py <type>`, and the bench's
   measurement when one is at hand: docs/TILE_MEMORY.md), and the words of its controls in
   `screen_manager/translations/en.json` (then the other languages).
5. Run `tools/generate_catalogue.py`, `python tests/catalogue_conformance.py`, `python tests/memory_conformance.py`, add a case to `KINDS` in
   `tests/test_layout_audit.py` (it fails until the type has one, or an `EXCLUDED` entry with the reason the preview
   cannot draw it), and run `tools/check.sh`.
6. Look at the tile and its card once on a glass of e-paper: `tools/render/run.py reterminalsticky-portrait` with the
   round that draws it (docs/PAPER.md, "Seeing it without a screen"). The ink audit reads every picture of that
   board, and no other check draws a paper board: the render sample has none.

### What a new type touches

The remote tile (firmware 0.22.0, with its keypad and its commands per integration) touched all of these. A file
marked *generated* is written by the tool named and never edited by hand.

- **Firmware** (`components/smart_display`): the tile renderer is the parts `*_lvgl.h`, which `runtime_tiles.h` lists in their order. A
  type's places in it: `tile_controls.h` has the lists written by hand per domain (`accent` for its colour,
  `runtime_card_domain` and `tap_route` for what a tap and a hold do) and what `panel_available` asks of an entity
  beyond its type having the control (its controls and small slider come from the catalogue), `tile_tap_lvgl.h` a tap
  of the type's own, `card_kinds_lvgl.h` its card (one row per kind), `tile_words_lvgl.h` `icon_for` (the icon
  when the add-on sends none), `runtime_model.h` any new state field and whether the type counts as available and
  active, `receive_types.h` the new attributes. A state the card shows by colour takes a part of `theme_parts.h`
  (docs/GLASS_KINDS.md, "Adding a part"). Tests in `tests/test_tile_controls.cpp` and a C++ test of the card's layout.
- **Catalogue**: `catalogue/<type>.yaml`, with the attributes the screen needs beside every tile's (`attributes`, see
  "The keys of a type's file"); `catalogue/_ha.json` (generated by `tools/read_ha_source.py`). A type that needs a new
  key of its own (as `keypad` and `map` did) adds it to `TOP` in `tools/generate_catalogue.py` and reads it in
  `screen_manager/app/catalogue.py`. `tools/generate_catalogue.py` then writes its outputs (generated, see "How it
  fits together").
- **Add-on** (`screen_manager/app`): `DOMAIN_ICONS` and the domains `accent()` treats as on in `header_bar.py` (the
  colour itself is the tile's, held to `tile_controls::accent` by `tests/test_editor_parity.py`); the default icons in
  `tile_icons.py` (`HA_DEFAULTS`, `DEFAULTS`, which mirrors the firmware's `icon_for`, and `BIG_GLYPHS`). Then
  `tools/generate_icons.py` (generated: the glyph lists in `packages/core.yaml`, `web/src/assets/tile-icons.woff`,
  `components/smart_display/tile_icon_names.h`) and `tools/generate_page_rules.py` (generated:
  `web/src/model/page-rules.json`, held by `tests/test_page_conformance.py`).
- **Editor** (`web/src`): `model/library.ts` (`FILTERS`, `ALIAS`, `entryTone`), `model/layout.ts` (`domains` for its
  sign and colours, `ACTS_ON_TAP` and `SWITCHES_ON_TAP` for what a tap does, held to `tap_route` by
  `tests/test_editor_parity.py`), `model/tile-palette.ts` (its domain
  lists), and `model/auto-layout.ts` when Auto layout should treat it as more than a plain tile. A card's
  face needs nothing in the editor: the firmware preview draws it.
  `web/tests/catalogue.spec.ts` fails on a type without its sign or its place in the library. Then
  `npm test && npm run build`, and commit `screen_manager/app/static` (generated) with it.
- **Translations**: in every full language under `screen_manager/translations/` (`tools/i18n.py check` fails on a
  missing key): `addon.labels.controls.<type>.<control>`, `editor.library.filters.<type>` and `editor.domains.<type>`.
- **Firmware preview** (generated): `web/wasm/generate_renderer_manifest.py --check` fails once the firmware sources
  moved; `sh web/wasm/build.sh` rebuilds it, or `.github/workflows/preview.yml` does on the branch (docs/RELEASING.md).
- **Tests**: a `KINDS` case in `tests/test_layout_audit.py`; an example state in `tools/tile_memory_examples.json`
  (`tests/test_tile_memory.py` fails on a type without one); `tests/catalogue_conformance.py` rewrites
  `tests/fixtures/catalogue-conformance.json` (generated); a `tests/test_<type>_tiles.py`. The parity of firmware and
  editor (`tests/test_editor_parity.py`) takes its types from the catalogue, and `tests/test_glass_kinds.py` fails on
  a card that asks which glass it is on. A render stage in `tools/render/run.py` when the card has a moment worth
  drawing, and the same stage on a board of e-paper (step 6).
- **Release**: `tools/affected_boards.py`, then the shared firmware number (`SCREEN_FIRMWARE_VERSION` in
  `packages/core.yaml`, `FIRMWARE_VERSION` in `screen_manager/app/core/versions.py`), `tools/generate_board_shapes.py`,
  `screen_manager/config.yaml` and the CHANGELOG (docs/BOARD_RELEASES.md, "A shared fix or feature"); the user docs
  that list the tile types (README_EXTENDED.md, docs/EASY_SETUP.md).

## When Home Assistant changes

Home Assistant's code is written in Python 3.14, so the reader runs under it:

```sh
git clone --depth 1 https://github.com/home-assistant/core /tmp/ha-core
uv run --no-project --python 3.14 python tools/read_ha_source.py /tmp/ha-core
git diff catalogue/_ha.json
```

Until 2026.11 Home Assistant names its actions by constants (`SERVICE_TURN_ON`), from 2026.12 by enum members
(`WaterHeaterService.TURN_ON`). The reader takes both, and stops at an action whose name it cannot resolve instead of
leaving it out (`tests/test_read_ha_source.py`). People run older releases too: read the previous one with
`--check --release` as well, and where it lacks something (`newer:` lines), no keypad may need it, and no option without
its `needs`: the app holds an option's `needs` against the actions and flags of the Home Assistant it runs in. Measured on
2026-12-03: 2026.10.0 and 2026.12.0 give the same flags and actions for every type.

A remote's commands are read the same way, from Home Assistant and the exact library versions its integrations pin
(fetched from PyPI into `.esphome/remote-libs/`):

```sh
python3 tools/read_remote_commands.py /tmp/ha-core
python3 tools/generate_catalogue.py
git diff catalogue/_remote_commands.json
```

Each integration has one rule in that script that names where its remote.py looks a command up. A rule that finds
nothing stops the script: read that integration's remote.py again.

The diff is exactly what Home Assistant changed for our types: a new flag, an action that asks another flag, one that
is gone. `tools/generate_catalogue.py` then says which of our options name something that no longer exists.
`tools/check.sh` runs the same comparison when `HA_CORE` names a checkout. CI has none, so
`.github/workflows/ha-source.yml` does it once a week (and by hand, with any tag or branch) against the newest Home
Assistant release: a sparse clone of only the files the two readers open, both `--check`s, and the diff in the run's
summary when one fails. It passes `--release`: a snapshot taken from a dev build ahead of that release may know more,
which the summary lists, and only what the release has that the snapshot lacks or contradicts fails
(`tools/ha_release.py`). A remote's commands are compared with `--ignore-pins`, without the library versions they were
read from. Without the flags the comparison stays exact, as `tools/check.sh` runs it.

## Updating keeps what people have

`tests/test_compat_0431.py` runs every tile the app of 0.4.31 could save (every type, size and option, on three grids)
through this app and compares with what that release stored and sent (`tests/fixtures/compat/golden-0.4.31.json.gz`):
every saved page loads, compiles to the same tiles, asks no newer firmware and keeps every setting, and a screen that
is not updated gets what it got before, apart from a listed, intended fix. `web/tests/compat-0431.spec.ts` checks the
editor loads the same pages. A change to the catalogue that breaks a saved layout fails these tests.
