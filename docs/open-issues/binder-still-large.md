# Large files and long functions left

## Where it stands
`components/smart_display/runtime_tiles.h` was one file of 14,333 lines. It went to 4,550 on 2026-11-16 and is 290 since
2026-12-22: it is now the list of the tile renderer's parts, in the order they are read, and draws nothing itself
(docs/ARCHITECTURE.md, "The binder and its parts"). In the same work:

- `render_slot` and the tall tile, which decided what a tile is and drew it in one function, became a plan of its size,
  a row for each tile that draws itself (`tile_faces_lvgl.h`) and a row for each card (`card_kinds_lvgl.h`).
- The reader of the app's messages became a table with a function for each message (`page_receiver.cpp`, `receive_*.h`).
- Keys, words, rows of choices and sliders come from one kit (`kit.h`).
- The long drawing functions (a tile's controls, the clock's faces, the player, the starting screen, a settings row, the
  energy history, the weather, history, vacuum, climate and cover cards) each became a struct with what the card knows, a
  plan, and a short function for each part.

Every step was held against the build before it, to the pixel and to the action sent (`tools/compare_glass.py`,
docs/TESTING.md); where that tool does not look (the starting screen, the settings, the energy history, the glass's own
check) old and new were drawn over a list of cases and their coordinates, words and colours compared. The CYD's image
came out 25 KB smaller.

## What is left
- Functions between 125 and 170 lines. Plain rules, easy to prove: `plan_full` (`calendar_card.h`), `layout`
  (`climate_card.h`), `plan` (`keyboard.h`), `layout_with` (`media_card.h`), `setup` (`light_controls.h`). Drawing:
  `render` (`module_energy_flow.h`), `draw_over` (`module_vacuum_tile.cpp`), `rooms_view` (`module_vacuum_card.cpp`),
  `storage_panel` and `draw` (`module_energy_history.cpp`), `build` (`module_doorbell.cpp`).
- Functions that work with the panel, a stream or the network, where no picture on a computer proves a change:
  `camera_open` (`full_view_lvgl.h`), `show` and `open` (`live_view.cpp`), `download` (`picture_fetch.cpp`), `wish_write`
  (`optimistic_lvgl.h`). Each wants a board on the bench before and after.
- `screen_manager/app/server.py` is 8,300 lines and `plugins.py` 3,200. The same waits there; `plugins.py` has a seam
  (what a tile gets: its parts, their room, the fetch's answer).

## Pointers
`tests/firmware_sources.py` (`runtime_source`, `receiver_source`), docs/TESTING.md ("A test reads behaviour, not lines").
