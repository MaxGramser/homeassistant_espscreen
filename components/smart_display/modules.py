"""The tiers and the modules of the firmware (docs/MODULES.md).

A screen's tier follows from its flash, never from a board's name or its look: a board with less than 8 MB is `lite`
(the CYD and every other 4 MB board, close to their update slot), every other board is `full`. A host build has no
flash and says the one it stands in for (`smart_display: flash_mb:`, tools/render/host.py).
A module is a piece of the UI that only a tier has room for. It lives in module_<name>.h beside the shared code
(ESPHome copies a component's own folder, not folders inside it), is reached from the shared code only inside `#ifdef`
of its define, and so a lite screen never compiles a byte of it.

tools/generate_board_shapes.py reads this table for boards.json (what the add-on and the editor know a board has), and
tests/test_modules.py checks that no module code is reached without its define, and that a module's screens say its
`hello` features inside its define alone.
"""

TIERS = ("lite", "full")
# Below this the board is lite.
FULL_FLASH_MB = 8

# name: the lowest tier that has it, the define its code is gated by, whether the editor's firmware preview
# (web/wasm, docs/EMULATOR_ARCHITECTURE.md) is built with it, and what its screens say in their hello.
#
# `preview`: the preview is this firmware compiled for the browser. It takes every module that draws from what the
# add-on sends, and leaves out the ones that need a part it has none of (a finger's edge swipe, live pictures, a
# microphone). web/wasm/build.py and generate_renderer_manifest.py read this column; until 2026-11-15 they named three
# modules by hand, so the preview drew no sections while the app said it did.
#
# `units`: the source files of a module, module_<unit>.cpp, when it has more than module_<name>.cpp (the preview's
# build compiles them by this; ESPHome compiles every file of the component).
#
# `hello`: the features a screen with the module says in its hello (`features.add(...)` in packages/core.yaml, inside
# the module's #ifdef and nowhere else), which the add-on checks before it sends what only the module draws. A feature
# is named for what the screen does, not always for its module (todo says `todo_card`, cover_groups `group_covers`); a
# module that needs no answer of its own says none. tests/test_modules.py holds core.yaml to this column.
MODULES = {
    # Up from the bottom edge opens a window of every page to pick from; lite goes home as before. It says nothing in
    # its hello: a page left out of it says `"dock": false` in its own message, which a screen without it reads past.
    "dock": {"min_tier": "full", "define": "SD_MOD_DOCK", "preview": False, "hello": ()},
    # The vacuum card with its map, its rooms and its routines; lite keeps the card it had.
    # Its larger tile (the map, the rooms and the keys) is the module's second unit, module_vacuum_tile.cpp, and what moves
    # on it (the floor, the robot on its map) the third, module_vacuum_floor.cpp.
    "vacuum_card": {"min_tier": "full", "define": "SD_MOD_VACUUM_CARD", "preview": True,
                    "hello": ("vacuum_card", "vacuum_tile", "vacuum_floor", "vacuum_live"),
                    "units": ("vacuum_card", "vacuum_tile", "vacuum_floor")},
    # A cover group's page, a card per cover, behind a key on its card; lite keeps the cover card alone.
    "cover_groups": {"min_tier": "full", "define": "SD_MOD_COVER_GROUPS", "preview": False, "hello": ("group_covers",)},
    # The clock library (docs/CLOCK_FACES.md): the faces the clock tile and the screensaver share, beside the
    # screensaver's Glass, Classic and Bauhaus; lite keeps the digital clock on its screensaver and the four faces of
    # clock_tile_lvgl.h on its tiles. `clock_library` (firmware 0.60.0+): the tile and the screensaver draw its faces.
    "clock_faces": {"min_tier": "full", "define": "SD_MOD_CLOCK_FACES", "preview": True,
                    "hello": ("clock_faces", "clock_library")},
    # The clock tile's own page (module_clock_page.cpp, docs/CLOCK_FACES.md "The clock's page"): a tap or a hold on a
    # clock tile opens the time with its seconds, how far the day, week, month and year have come, and the calendar's
    # facts. It needs nothing from the add-on, so it says nothing in the hello; on lite the clock tile does nothing.
    "clock_page": {"min_tier": "full", "define": "SD_MOD_CLOCK_PAGE", "preview": False, "hello": ()},
    # A doorbell's ring opens its camera live with a chime, on a screen that streams (a P4); lite shows alerts only.
    "doorbell": {"min_tier": "full", "define": "SD_MOD_DOORBELL", "preview": False, "hello": ("doorbell",)},
    # A camera's controls (docs/CAMERA.md, "Controls"): a panel beside or under the picture of its full view with the
    # directions, the zoom, the day and night mode and its switches, as the app found them on the camera's device; lite
    # opens the picture alone. Its screens say `camera_controls` where they draw camera pictures at all.
    "camera_controls": {"min_tier": "full", "define": "SD_MOD_CAMERA_CONTROLS", "preview": False, "hello": ("camera_controls",)},
    # Calls between screens (docs/CALLS.md): needs a microphone, a speaker and live pictures, which only a P4 has together.
    "call": {"min_tier": "full", "define": "SD_MOD_CALL", "preview": False,
             "hello": ("call", "call_direct", "call_room"), "units": ("call", "zoom_room")},
    # The template tile: a text Home Assistant renders from a template, as rows the app sends; lite is not offered it.
    "text_card": {"min_tier": "full", "define": "SD_MOD_TEXT_CARD", "preview": True, "hello": ("text_card",)},
    # A light's presets: round keys on its tile and its card that set a colour and a brightness; lite draws the slider.
    "light_presets": {"min_tier": "full", "define": "SD_MOD_LIGHT_PRESETS", "preview": True,
                      "hello": ("light_presets",)},
    # The to-do card: a list to tick, its full screen and the keyboard that adds an item; lite has no to-do tile.
    "todo": {"min_tier": "full", "define": "SD_MOD_TODO", "preview": True, "hello": ("todo_card",)},
    # A text's field: a Home Assistant text or input_text edited with the keyboard; lite shows the value only.
    "text_edit": {"min_tier": "full", "define": "SD_MOD_TEXT_EDIT", "preview": True, "hello": ("text_edit",)},
    # Sections on a page (docs/PAGES.md "Sections"): blocks of cells with a title, an icon and a panel; lite gets the
    # same tiles in the same cells, without the sections.
    "sections": {"min_tier": "full", "define": "SD_MOD_SECTIONS", "preview": True, "hello": ("sections",)},
    # The energy history (docs/ENERGY_HISTORY.md): a day, a week, a month or a year of the house's use, its solar and its
    # devices, behind the energy card's circles and a device's tile; lite keeps the power graph a circle opens. It asks
    # the app for the numbers, which answers only a screen that says energy_history.
    "energy_history": {"min_tier": "full", "define": "SD_MOD_ENERGY_HISTORY", "preview": False, "hello": ("energy_history",)},
    # The calendar card's grids (module_calendar_grid.h): the columns and the week on a card, and the week, the month
    # and a tall day's hours on its full screen. Lite keeps the card up to its agenda, and a full screen of Up next and
    # the day's list. The app sends both the same, so the module says nothing in its hello.
    "calendar_grid": {"min_tier": "full", "define": "SD_MOD_CALENDAR_GRID", "preview": True, "hello": ()},
    # The energy card's flow (module_energy_flow.h): power-flow-card-plus's circles, lines and running dots. Lite draws
    # the same moment as rows, one source to a row with its power (energy_rows.h). Nothing in its hello either.
    "energy_flow": {"min_tier": "full", "define": "SD_MOD_ENERGY_FLOW", "preview": True, "hello": ()},
    # A cover drawn as a window, in the styles Window and Real (docs/COVERS.md, module_cover_window.cpp); lite draws its
    # covers flat. The app offers the two styles where boards.json lists the module and the glass has shades to mix.
    "cover_window": {"min_tier": "full", "define": "SD_MOD_COVER_WINDOW", "preview": True, "hello": ("cover_window",)},
    # Two tiles that are what they show (docs/SCENES.md): a light's card filled with its light, the display Glow, and a
    # weather card that is the sky outside, the display Sky. Each is a tile's own choice; lite gets the standard tile.
    "scene_tiles": {"min_tier": "full", "define": "SD_MOD_SCENE_TILES", "preview": True,
                    "hello": ("light_glow", "weather_sky")},
    # Icons that move while what they stand for is at work, and the pill that slides along a thermostat's modes
    # (docs/MOTION.md "An icon that moves"); lite keeps its letters and its pill stands. Nothing in its hello: the app
    # sends both the same.
    "living_icons": {"min_tier": "full", "define": "SD_MOD_LIVING_ICONS", "preview": True, "hello": ()},
    # The screensaver on the settings page (docs/SCREENSAVER.md, "On the screen itself"): a card under Standby & night
    # with Show in standby, the step it shows first and the face of each step, which the app sends as op "saver_menu"
    # and changes on a tap (esphome.screen_saver_choice). Lite keeps the screensaver in the app alone. Not in the
    # preview: a tap there has no Home Assistant to tell, and the editor has the same choice beside it.
    "saver_menu": {"min_tier": "full", "define": "SD_MOD_SAVER_MENU", "preview": False, "hello": ("saver_menu",)},
}


# The features of a module's hello that a glass of ink does not say, though its board has the module: what they draw moves
# (docs/PAPER.md, "A still glass").
MOVING = ("vacuum_floor", "vacuum_live", "light_glow", "weather_sky")

# What ESP-IDF leaves out of a lite screen, besides the modules: WPA3 (docs/MODULES.md, "What else lite leaves out").
# It is 62.6 KB of the CYD's image (measured 2026-12-09 on ESPHome 2026.11.1). Without it a screen joins a WPA2 network
# and a mixed WPA2/WPA3 one as before, over WPA2, but not a network that allows WPA3 alone. A screen whose own YAML sets
# one of these options keeps its own value (an Override that puts WPA3 back).
LITE_SDKCONFIG = {
    "CONFIG_ESP_WIFI_ENABLE_WPA3_SAE": False,
    "CONFIG_ESP_WIFI_ENABLE_WPA3_OWE_STA": False,
}


def sdkconfig_for(tier, own):
    """The ESP-IDF options a screen of `tier` gets, less those its own `sdkconfig_options` set."""
    options = LITE_SDKCONFIG if tier == "lite" else {}
    return {name: value for name, value in options.items() if name not in own}


def preview_modules():
    """The names of the modules the editor's firmware preview is built with, in the table's order."""
    return [name for name, m in MODULES.items() if m["preview"]]


def units_of(name):
    """The source files of module `name`, as module_<unit>.cpp names: its `units`, or the one named after it."""
    return list(MODULES[name].get("units", (name,)))


def tier_for_flash(flash_mb):
    """The tier of a board with `flash_mb` MB of flash; None (a host build) is full."""
    return "full" if flash_mb is None or flash_mb >= FULL_FLASH_MB else "lite"


def modules_for(tier):
    """The names of the modules a screen of `tier` gets, in the table's order."""
    rank = TIERS.index(tier)
    return [name for name, m in MODULES.items() if TIERS.index(m["min_tier"]) <= rank]
