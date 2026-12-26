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

The app went the same way: `server.py` (8,300 lines) is now the start of the app alone, with `routes/`, `manager/` and
`home_assistant/` beside it; `plugins/`, `core/`, `firmware/`, `reports/` and `build_server/` were one file each and are
packages with a file per subject (docs/APP_ARCHITECTURE.md). Each was held against the code before it on random input.

## Solved
2026-12-22. No function of the firmware or the app is over a hundred lines, and `tests/test_function_length.py` keeps it so.
The host renders' own scripts (`tools/render/run.py`) still have long rounds: a list of steps for a finger, read from top to
bottom.

## Pointers
`tests/firmware_sources.py` (`runtime_source`, `receiver_source`), docs/TESTING.md ("A test reads behaviour, not lines").
