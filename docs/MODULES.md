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
    "dock": {"min_tier": "full", "define": "SD_MOD_DOCK", "preview": True, "hello": ()},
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
- **scene_tiles** (full): a light's card filled with its light, a weather card that is the sky and a scene in the colours of
  its lamps (docs/SCENES.md,
  `module_scene_tiles.cpp` with its header, `light_glow.h`, `weather_sky.h`, and `module_scene_colours.cpp` with its
  header and `scene_colours.h`). Its screens say `light_glow`, `weather_sky` and `scene_colours` in their hello; any other gets the standard tile.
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
- **dock** (full, nothing in the hello): the pages as icons with their names on a floating shelf, the page on the glass on a
  patch of its own (`module_dock.h`). A tap goes to a page and the patch glides there. The shelf is a whole number of
  tiles wide, two at least and one more until every page fits, in the middle of the glass and a little off its foot. Every
  size is `dock_layout.h`'s, and every rule of what a finger does to it `dock_motion.h`'s; both are free of LVGL, and
  `tests/test_dock_layout.cpp` and `tests/test_dock_motion.cpp` run them on every glass that has a Dock.
  - *Over the page*, on every glass: up from the bottom edge on a page of tiles brings it, and so does a tap on the page
    dots, whose key is as wide as the dots it shows (`dock::dots_fit`), so all the rest of the bar is the chevrons'; a tap
    on them within `LEAFING_MS` of one on a chevron is that chevron's. The shelf rides on the finger until it lets go; a
    flick, or more than a quarter of it in view, opens it, and it goes on at the finger's speed (`sheet_motion.h`). The
    page dims in one step the moment the finger lifts, on the pixels on the glass where a board has a frame buffer
    (`screen_motion.h`), else through LVGL once the shelf stands. The page bar is away while the shelf lies over it. A tap
    beside it or a drag down closes it, and a second swipe up goes home. Over anything that covers the page (a card, a
    camera, the settings page) the swipe is Back alone (`edge_move` in `edge_swipe_lvgl.h`).
  - *Under the tiles*, where the setting **Dock always visible** is on (docs/SETTINGS.md): a lit glass larger than 4 inches
    (`dock_layout::large_enough`). It stands in the place of the page bar, and the tiles leave it the room
    (`Foot` in `tile_grid_lvgl.h`, `dock_layout::band`); with the setting off the page bar keeps its own, lower band. A
    detail page has Back in the top bar then. The swipe up from the bottom goes home.
  - *More pages than fit.* A shelf over the page shows the last one half, as a phone does; one that stands has an arrow in
    the free room at each side. On both a flick goes one part on, never more, however hard it was: where the pages come to
    rest follows from the speed the finger lets go at, as Apple's "Designing Fluid Interfaces" (WWDC 2018) has it. A slow
    drag stops at the nearest page, and past an end the pages give and come back. On a still glass (paper) nothing follows
    a finger, so there the arrows stand on the shelf itself.
  - *What it shows.* A page's icon is the one its page settings choose (`icon` in its message), else the one the app finds
    for it from its name or its tiles (`dock_icon`, docs/PAGES.md). An app that sends neither gets the house for page 1 and
    the first tile's icon for the others. A page left out (`"dock": false`, **Show this page in the Dock**) or out of swiping is not in
    it; with every page left out the swipe goes home. On lite, up from the bottom goes home.
- **sections** (full): sections on a page, blocks of cells with a title, an icon, a panel and a summary (docs/PAGES.md
  "Sections", `module_sections.h`, with the pure `section_layout.h` beside it). Its screens say `sections` in their
  hello and ESP Screens sends them each page's sections and their summaries (`sums`); the editor offers sections where
  `boards.json` lists the module, and lite gets the same tiles in the same cells without them. The console and the widget
  column are sections of a kind (`spot_view.cpp`, `spot_modes.cpp`, docs/PAGES.md "The console and the widget column"),
  so lite has neither.
- **takeover** (full): a plugin's tile over the whole page that draws behind the bars too (docs/PLUGINS.md "Takeover",
  `module_takeover.h`), and a media player that does the same with its cover (docs/MEDIA_SHOW.md, `media_show.h`,
  `media_show_lvgl.h`). It trades the bars' looks as sections does, so it is never built without that module. Its
  screens say `takeover` in their hello, and `media_takeover` where the glass is not of ink.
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
