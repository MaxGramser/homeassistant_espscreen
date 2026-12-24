# Tiers and modules

Not every board has room for every part of the UI. The boards with 4 MB of flash (the CYD first) are close to the end
of their update slot, while the others have 8 MB or more. Instead of checking per board what fits, every screen has a
**tier**, and the parts only the larger tier has room for are **modules**.

## The tier

The tier follows from the flash the firmware is built for, never from a board's name or its look:

| Tier | Flash | Boards |
|---|---|---|
| `lite` | less than 8 MB | every board that includes `packages/hardware/flash-4mb.yaml` |
| `full` | 8 MB or more | every other board |

`components/smart_display/__init__.py` reads `esp32: flash_size` while the firmware is built and defines
`SD_TIER_LITE` or `SD_TIER_FULL`, plus the define of every module that tier has. A new board gets its tier without a
line in its file. A host build (the renders) has no `esp32` block, so `tools/render/host.py` gives a 4 MB board
`smart_display: flash_mb: 4` and it builds lite there too. The look (`standard` or `compact`) is a separate thing: it sets sizes, not what the firmware has.

## What else lite leaves out

Besides the modules, a lite screen is built without WPA3 (`LITE_SDKCONFIG` in `modules.py`, set by the component's
`_tier`): ESP-IDF's WPA3-SAE and OWE, 62.6 KB of the CYD's image on ESPHome 2026.11.1. Such a screen joins a WPA2
network and a mixed WPA2/WPA3 network as before, over WPA2, but not a network that allows WPA3 alone. Most routers
offer WPA2 and WPA3 together on 2.4 GHz by default, and many smart home devices need WPA2 there. A screen whose own
YAML sets one of these options in `esp32: framework: sdkconfig_options:` keeps its own value, so an Override can put
WPA3 back on a screen that needs it, at the cost of that room. `tests/test_modules.py` holds both.

## A module

A module is listed in `components/smart_display/modules.py` with the lowest tier that has it, its define, whether
the editor's firmware preview is built with it, and the features its screens say in their hello:

```python
MODULES = {
    "dock": {"min_tier": "full", "define": "SD_MOD_DOCK", "preview": False, "hello": ()},
    "todo": {"min_tier": "full", "define": "SD_MOD_TODO", "preview": True, "hello": ("todo_card",)},
}
```

`preview` is the one place that says what the preview in the editor draws (`web/wasm/build.py` and
`generate_renderer_manifest.py` read it): a module that draws from what the add-on sends is in it, one that needs a
part the browser has none of (an edge swipe, live pictures, a microphone) is not. A module of more than one source file names them
in `units` (the vacuum card is `module_vacuum_card.cpp` and its larger tile `module_vacuum_tile.cpp`), and the
preview's build compiles each (`modules.units_of`); ESPHome compiles every file of the component by itself.
`tests/test_modules.py` holds that every `module_*.cpp` is a unit of some module.

`hello` is what a screen with the module says it can do: `packages/core.yaml` adds each of these features to the
screen's hello (`features.add(...)`) inside the module's `#ifdef`, and nowhere else, so a lite screen never says one.
The add-on checks the feature before it sends what only the module draws. A feature is named for what the screen does,
not always for its module: the module todo says `todo_card`, cover_groups says `group_covers`, and vacuum_card says
`vacuum_card`, `vacuum_tile`, `vacuum_floor` and `vacuum_live`. A module that needs no answer of its own says none: dock, whose page left out of it
says `"dock": false` in its own message, which a screen without the module reads past.

Its code lives in `components/smart_display/module_<name>.h` (and a `module_<name>.cpp` if it needs one, wrapped
whole in its `#ifdef`). It stays in the component's own folder: ESPHome copies no folders inside it. The shared code
includes and calls it only inside `#ifdef SD_MOD_<NAME>`, with the behaviour a lite screen keeps in the other branch. A lite screen therefore compiles and links none of it, and its flash use does
not change.

`tools/generate_board_shapes.py` writes each board's `tier` and `modules` into `screen_manager/app/boards.json`, so
the add-on and the editor offer a module's options only on boards that have it.

## Adding a module

1. Add it to `MODULES` in `modules.py`, with `preview` true when the editor's firmware preview should draw it (the
   preview is then rebuilt: `web/wasm/build.sh`, or CI after the push) and its `hello` features.
2. Put its code in `components/smart_display/module_<name>.h`.
3. Reach it from the shared code only inside `#ifdef` of its define, and keep the lite behaviour in the other branch.
4. Say it in the hello: for each feature of its `hello`, `features.add("<feature>")` in the hello of
   `packages/core.yaml`, inside `#ifdef SD_MOD_<NAME>`, with a comment that says what the add-on sends for it.
5. Where the add-on sends something only the module draws, it sends it to a screen whose hello says that feature, and
   keeps what the screen had for any other: for sections `SECTIONS_FEATURE in features` (`core/grid.py`, read in
   `routes/screen_view.py`), for the others a constant of their own (`FEATURE` in `vacuum_card.py`, `cover_groups.py`,
   `text_tile.py`, `todo_feed.py` and `doorbell.py`, `FACES_FEATURE` in `screen_saver.py`, `CALL_FEATURE` in
   `manager/calls.py`). A lite screen, or one built before the module, says nothing and gets what it had.
6. If the add-on or the editor offers something for it, check the board's `modules` in `boards.json`
   (`core.has_module`).
7. Give it a line under "The modules" below: what it draws, its doc and its files, what its hello says and what ESP
   Screens sends it, and what lite keeps.
8. Run `tools/generate_board_shapes.py` and `tests/test_modules.py`, which fails on a module named outside its guard,
   and on a `hello` feature that `packages/core.yaml` does not say, says outside the module's define, or says inside it
   without the table naming it.

## The modules

- **calendar_grid** (full, nothing in the hello): the calendar card's columns and its week on a card, and the week, the
  month and a tall day's hours on its full screen (docs/CALENDAR.md, "On a board with 4 MB of flash",
  `module_calendar_grid.h`, included by `calendar_card.h`). Lite climbs the card's ladder up to the agenda and keeps a
  full screen of Up next and the day's list.
- **energy_flow** (full, nothing in the hello): the energy card's diagram, its circles, lines and running dots
  (docs/ENERGY.md, "On the glass", `module_energy_flow.h`, included by `energy_view.cpp`). Lite draws the same moment
  as rows (`energy_rows.h`).

- **vacuum_card** (full): the vacuum card with the robot's map, cleaning per room and the robot's routines
  (docs/VACUUM.md, `module_vacuum_card.cpp` with its header). Its screens say `vacuum_card` in their hello and ESP Screens sends them the
  card's block (`vc`); lite keeps the card it had (`render_vacuum_detail`). The same module draws a robot's larger tile
  (`module_vacuum_tile.cpp`): its hello says `vacuum_tile` too, and any other screen gets the tile's keys instead. What
  moves on that tile is its third unit, `module_vacuum_floor.cpp`: the floor a robot drives on (`vacuum_floor`) and the
  robot over its own map (`vacuum_live`). A glass of ink says neither (`MOVING` in `modules.py`).
- **living_icons** (full): an icon that moves while what it stands for is at work, and the pill that slides along a
  thermostat's modes (docs/MOTION.md, "An icon that moves", `module_living_icons.cpp` with its header). It says nothing in
  its hello: the app sends both the same. Lite keeps the font's letters and a pill that stands, pixel for pixel as before.
- **cover_groups** (full): a cover group's page, a card per cover (`module_cover_groups.h`, included by
  `group_page.h`), behind a key on the group's cover card where a light group's lamps key stands (on its colour card,
  or beside the power key on its light card when the group only dims or switches, GitHub #458) (docs/RESPONSIVE.md,
  "A cover's controls by its room"). Its screens say `group_covers` in their hello and ESP Screens sends them the
  group's covers (`covers`, `cover_groups.py`); lite keeps the cover card alone.
- **cover_window** (full): a cover drawn as a window, in the styles Window and Almost real (docs/COVERS.md,
  `module_cover_window.cpp` with its header, which keeps the picture `cover_scene.h` draws). Its screens say
  `cover_window` in their hello, and the editor offers the styles only there. Lite draws every cover flat, with the same
  sides and the same movement.
- **scene_tiles** (full): a light's card filled with its light and a weather card that is the sky (docs/SCENES.md,
  `module_scene_tiles.cpp` with its header, `light_glow.h` and `weather_sky.h`). Its screens say `light_glow` and
  `weather_sky` in their hello; any other gets the standard tile.
- **clock_faces** (full): the clock library the clock tile and the screensaver share (docs/CLOCK_FACES.md), and the
  screensaver's Glass, Classic and Bauhaus beside the digital clock (docs/SCREENSAVER.md, "Clock faces",
  `module_clock_faces.h`, included by `runtime_tiles.h` before `clock_tile_lvgl.h`, drawn by `clock_tile.cpp`). Its screens say `clock_faces` and
  `clock_library` in their hello; ESP Screens sends them the screensaver's face (`cf`) and a tile's face of the library.
  The editor offers faces only where `boards.json` lists the module. Lite keeps the digital clock on its screensaver
  and the four faces of `clock_tile.cpp` on its tiles.
- **clock_page** (full): the clock tile's own page, which a tap or a hold on a clock tile opens (docs/CLOCK_FACES.md,
  "The clock's page", `module_clock_page.cpp`, `clock_page.h`). It needs nothing from ESP Screens and says nothing in
  its hello. Lite keeps a clock tile that does nothing under a finger.
- **text_card** (full): the template tile, `screen.text` (docs/TEXT_TILE.md, `module_text_card.cpp` with its headers).
  Its screens say `text_card` in their hello, with `text_tiles` and `text_bytes` in their caps, and ESP Screens offers
  the tile and sends its rows (`md`) to those only; the editor offers it where `boards.json` lists the module.
- **light_presets** (full): a light's presets, round keys on its tile and its card that set a colour or a white shade
  and a brightness (docs/LIGHT_PRESETS.md, `module_light_presets.h`). Its screens say `light_presets` in their hello and
  ESP Screens sends them the controls `presets` and `brightness_presets`; the editor offers them where `boards.json`
  lists the module, and lite draws the brightness slider. The editor's firmware preview draws them too.
- **call** (full): calls between screens (docs/CALLS.md, `module_call.cpp` with its header). Its screens say `call` in their hello
  when they stream and have a microphone and a speaker, and ESP Screens sends them the ops `call` and `contacts`; the Call tile
  `screen.call` is offered where `boards.json` lists the module. The editor's firmware preview draws the tile and calls nobody.
- **doorbell** (full): a doorbell's ring (the event `esp_screens_doorbell`) opens its camera full screen, live with its
  sound and a chime (docs/DOORBELL.md, `module_doorbell.cpp` with its header). Its screens say `doorbell` in their hello
  when they stream (a P4), and ESP Screens sends them the op `doorbell`; every other screen gets the camera's alert.
- **camera_controls** (full): a camera's directions, zoom and switches in a panel beside or under the picture of its full
  view (docs/CAMERA.md, "Controls", `module_camera_controls.cpp` with its header, `camera_controls.h`). Its screens say
  `camera_controls` in their hello when they show pictures, and ESP Screens sends them the `cc` block of a camera.
- **todo** (full): the to-do card, a Home Assistant to-do list as a list to tick, its full screen, and the keyboard that
  adds an item (docs/TODO.md, `module_todo.cpp` with its headers). Its screens say `todo_card` in their hello, with
  `todo_items` in their caps, and ESP Screens sends them the list's items (`todo`); the editor offers to-do lists where
  `boards.json` lists the module, and lite has no to-do tile.
- **text_edit** (full): a Home Assistant text's field, the value with the keyboard under the page's top bar
  (docs/TEXT_ENTITY.md, `module_text_edit.cpp` with its headers). Its screens say `text_edit` in their hello; the editor
  reads the module in `boards.json` and says on a lite board that its text tiles show the value only, which lite draws
  on the tile and on its plain card.
- **dock** (full, nothing in the hello): up from the bottom edge on a page of tiles opens the Dock, a small drawer at the bottom of the glass (at most 12 cm
  wide, the full width on a 4-inch glass) with every page as a small picture and its name, in one row or two. Two rows
  stand only where they leave a finger's room of the page above the drawer (7 mm, `ui::touch_min()`): on a small glass
  stood up (a 3.5-inch board, a reTerminal Sticky) two rows of pictures in the glass's own proportions are higher than
  the glass, so there the Dock is one row and its pages leaf. The numbers are `dock_layout.h`'s, which
  `tests/test_dock_layout.cpp` runs on every glass that has a Dock. On a glass of ink the Dock takes its form from the
  parts of the glass layer (docs/GLASS_KINDS.md): the page above the drawer is solid black while it stands
  (`theme::solid`), the dots are ink with the view on the glass a short bar (`theme::pager_dot`), and the grab line, each page's picture and its
  tiles have a line around them.
  Over anything that covers the page (a detail card, a camera, the settings page, a list of effects or of a group, a
  plugin's card) the same swipe is Back alone: it closes that and goes home, and the Dock opens only with a second
  swipe up from the page (`over_page` in `edge_swipe_lvgl.h`, `edge_move`).
  The drawer rides on the finger that opens it: its top stays under the finger until it lets go, and then a flick, or
  more than a quarter of the drawer in view, opens it the rest of the way; less, or a flick down, lets it fall back.
  Let go, it goes on at the finger's speed and comes to rest at its place (`sheet_motion.h`). The page behind it dims in
  one step on the moment the finger lifts: on a board with a frame buffer the pixels on the glass are darkened where
  they are (`screen_motion.h`, to the bit what LVGL would draw), so no tile is drawn again; elsewhere, or while a stream
  writes the glass, LVGL draws the dim once the drawer stands open.
  A tap on the page dots in the middle of the page bar opens it too: the dots are a key of their own over the inner
  ends of the two halves, as wide as the dots it shows (or "3 / 12") and never less than a finger needs
  (`dock::dots_fit`), so all the rest of the bar is the chevrons'. It was a fixed third of a 4-inch glass, and someone
  leafing quickly, whose taps land well inside the chevron, opened the Dock. For the same reason a tap on the dots
  within `LEAFING_MS` of one on a chevron is that chevron's.
  Sideways leafs through the pages when they do not all fit, a tap goes to a page, a tap above the Dock or a drag
  down closes it, and a second swipe up goes home. Where the pages do not all fit, the row of dots under them has a
  key at each end, a third of the drawer wide, that leafs a drawer's width back or on (`leaf` in `module_dock.h`,
  made with the page bar's `page_bar::half`). On a still glass a swipe is no way to leaf, since nothing follows the
  finger there, so the keys are the way and the strip goes to its place at once; on a lit glass they are a second
  way, and the strip slides. A page's **Show in Dock** setting (`navigation.showInDock` in the page document, on unless set
  off) leaves it out, and a page left out of swiping is never in it; its page message says `"dock": false` only for
  a page left out, which older firmware reads past. With every page left out, the swipe goes home. A page may have an
  icon of its own (`icon` in the page document, one of the pickable MDI icons, sent as its codepoint): the Dock then
  shows that icon instead of the page's picture. On lite, up from
  the bottom goes home.
- **sections** (full): sections on a page, blocks of cells with a title, an icon, a panel and a summary (docs/PAGES.md
  "Sections", `module_sections.h`, with the pure `section_layout.h` beside it). Its screens say `sections` in their
  hello and ESP Screens sends them each page's sections and their summaries (`sums`); the editor offers sections where
  `boards.json` lists the module, and lite gets the same tiles in the same cells without them.
- **saver_menu** (full): the screensaver's card on the settings page, under Standby & night: Show in standby, the step
  it shows first and the face of each step that has more than one (docs/SCREENSAVER.md, "On the screen itself",
  `module_saver_menu.cpp` with its header, the pure `saver_menu.h` beside it). It adds its rows to the part through
  `settings_screen::add_rows`. Its screens say `saver_menu` in their hello and ESP Screens sends them the card (op
  `saver_menu`, `screen_manager/app/saver_menu.py`) and takes a tap on it (`esphome.screen_saver_choice`); lite has no
  card, and its screensaver is chosen in the app alone. Not in the editor's preview: a tap there has nothing to tell.
- **energy_history** (full): the energy history (docs/ENERGY_HISTORY.md, `module_energy_history.cpp` with the pure
  `energy_history.h` beside it): a day, a week, a month or a year of the house's use, its solar and its devices, behind
  the energy card's circles and a device's tile. Its screens say `energy_history` in their hello and ESP Screens answers
  their questions (op `energy`) and marks a device's tile (`eh`); lite keeps the power graph a circle opens.
