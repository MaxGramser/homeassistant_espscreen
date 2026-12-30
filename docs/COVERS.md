# Covers

A curtain, a roller shade, a blind, a shutter, an awning, a garage door, a gate and a window each look like what they
are, close from the side they close from, and move as the real one moves. This document says what is drawn, who decides
it, how it moves under a finger and from Home Assistant, and what to change where.

## What a cover looks like

Four things decide it. Each is right by itself where Home Assistant knows enough, and each can be chosen per tile in
the editor (the tile's Cover section). `catalogue/cover.yaml`, `drawn`, is the one list of the choices.

| Choice | Option | By itself |
| --- | --- | --- |
| What it is | `cover_kind` | Home Assistant's device class. Without one, a plain panel. |
| Closes from | `closes` | A curtain from both sides, a gate from the left, everything else from the top. |
| Style | `cover_look` | Flat on a board with 4 MB of flash, Window on every other. Almost real is always a choice. |
| Colour of the cloth | `fabric` | The style's own: the cover's colour in Window, a dyed cloth in Almost real. |

Home Assistant has no word for the side a curtain closes from. Its icon and its arrows show a curtain of two halves and
its dialog draws one, so the screen starts with two and the tile can say left or right.

| Kind | Device classes | Sides it can close from |
| --- | --- | --- |
| Curtain | `curtain` | both, left, right |
| Roller shade | `shade` | top, bottom |
| Blind with slats | `blind` | top, bottom |
| Shutter | `shutter` | top, bottom |
| Awning | `awning` | top (open is out, so its arrows and its fill run the other way) |
| Garage door | `garage` | top |
| Gate | `gate` | left, right, both |
| Window | `window` | any: the side its hinges are on, or both for two sashes |
| Plain panel | `door`, `damper` and no class | any |

The three styles:

- **Flat**: areas of the cover's colour on its pale ground, with a handle in each edge that moves. The only style of a
  board with 4 MB of flash, and a choice on every other.
- **Window**: the cover before a window with the light outside.
- **Almost real**: woven cloth with folds, a wall, a sill and a garden. The room darkens as it closes. Never by itself,
  only where a tile chose it.

A window is the cover itself, so nothing hangs before it: its sash swings out on its hinges. Shut, it fills its frame. As
it opens, its free side comes nearer to the hinges and grows a little smaller, and the open air shows past it; wide open
it still shows a third of itself. Its handle stands on the free side, so it is dragged as every cover is. Hinges at the
top are what it has by itself, as a roof window with a motor has them. The sash has the colour of the frame, or the
colour chosen for the cloth, and the room stays as light when it is shut. Flat draws it as Home Assistant does, as a
plain panel, and so does a screen whose firmware does not know the kind yet.

Outside it is day, dusk or night, from the sunrise and sunset Home Assistant reports, else from the clock. A blind's
slats stand at the angle the blind reports, in the window and in a narrower window beside it that a finger turns them
with, drawn in the same style.

A blind that only turns its slats (Home Assistant reports a tilt position, but no position and no open and close) is
drawn as its slats alone: one window of them, in the tile's style and cloth, at the angle they stand. Slats are a
blind's whatever the cover is called and wherever it would close from, so the editor asks neither for such a cover,
only its style and cloth. In Flat it keeps its bar with the slats on it, which is that style's form of them. A cover
with neither a position nor a tilt position has its keys alone, and the editor shows no Cover section for it.

A glass of ink draws no window: a slider there is a level and nothing moves by itself (docs/PAPER.md).

## Where it is drawn

- **On a tile** with its position as a control, or with its keys on a tile of two rows, as large as the card has room (`cover_tile::window_layout`,
  docs/RESPONSIVE.md, "A cover's controls by its room"). A blind with its slats chosen gets
  both windows side by side, also on a tile one row high. Where its slats are all the tile shows (a blind that only
  turns them, or a tile with only them chosen) their window takes the cover's place, as large. A card too low for a
  window keeps its bar, which closes from the same side.
- **On the cover's own card**: the window, the slats beside it, the keys under it, with arrows that point the way the
  cover goes. A blind that only turns its slats has their window alone, with their angle under it. On a wide, low glass the keys stand beside the window in one stack (`cover_tile::card_keys`): a little
  lower where three whole keys just miss, and a blind's slat keys in a second stack, never narrower than a finger.
  The window is at most 110 by 70 mm, in the middle of the room it leaves: a larger one is no clearer, and every frame
  of a move draws all of it. Where the card has room for that and a stack of keys beside it (a 10-inch glass), the keys
  stand there, and a blind's slats get Home Assistant's open, stop and close of them too, under the cover's own, with its
  slanted arrows (a blind's icon on them would say the whole blind goes up or down).
  The picture behind a window is worked out once, when it is first drawn; the last one whose window went is kept, so a
  card closed and opened again shows at once. On a chip with two cores the other one works out every other row of its
  view. With Debug mode on, the log says what it costs: `Window WxH made in N ms` with its parts, and, once a second
  while a card's window is drawn, its paints and LVGL's frames around them. On a 10-inch glass (ESP32-P4), a card's
  window of 656 by 416 pixels: made in 136 ms (408 before the work above), almost all of it the view; the card's
  objects 4 ms; the first frame of the card 332 ms (599 before), 172 ms when it opens again; its slats move at about
  ten frames a second.
- **On a cover group's page**: each cover's bar.

The key of the end a cover stands at is faded and does nothing, in all three places. A cover whose state Home Assistant
only assumes (`assumed_state`, a motor that does not report back) keeps every key, as on Home Assistant's own dashboard
(`tile_controls::cover_keys`, `web/wasm/test_cover_keys.mjs`).

## How it moves

After Home Assistant's own dialog (`src/state-control/cover` of its frontend), with the second half it does not have.

The cover and its handle are two things, and they may stand apart. **The cover stands where Home Assistant last said it
is, and the handle where it was sent.** A line stands at the handle for as long as the cover is on its way to it.

| What happens | What the glass does |
| --- | --- |
| A finger drags the handle | Both follow the finger, one to one, from where the handle stood. Nothing jumps under it. |
| It lets go | The handle stays. The cover glides back to where it really is and waits. The action goes out once. |
| A finger taps the window | The handle goes to that place and the action goes out. |
| Open or close is pressed | The handle goes to that end at once. |
| Home Assistant reports a position | The cover glides there. |
| It says `opening` or `closing` | Two chevrons drift the way it goes, also where the cover reports no positions. The cover goes along by itself, slower and slower, and waits just before the end: many covers say their new position only when they stand still. The first position it does report on the way ends that, and what Home Assistant says when it stops is where it stands. |
| A finger takes the handle on the way | It drags from where the handle stands, and sends the cover elsewhere. Nothing waits and nothing is disabled. |
| Stop is pressed | The handle lets go of its goal and comes back to the cover. |
| The cover stops short, or the action is refused | The same: the handle comes back to the cover. |
| Something else takes the finger (a page turn) | Nothing goes out, and the handle goes back. |
| A cover that only opens and closes | It is pulled: it gives way with resistance, and past the middle it opens or closes on release. |
| A finger rests on a tile's window | The cover's card opens, as on every tile. |

A curtain's hem trails behind it and swings out when it stops. A cover with two halves takes the half the finger is on,
and shut, where they meet, the one the finger pulls away.

How long a request stands without a sign of the cover is the travel's rule, docs/OPTIMISTIC.md, "A cover on its way".

Only what moves is drawn: one step every 33 ms while something moves, the chevrons' own small boxes while only they do,
and no timer at all at rest. A cover that is off the glass stands at its end at once.

On a large glass the memory is what a frame waits for, not the sums. So a window is painted straight into the buffer LVGL
draws in, what the cloth hides is not painted first, and only the parts that are another picture are sent
(`cover_window::changed`). While a large window moves its folds are worked out once for every four rows, and exactly
again at rest. Measured on the 10-inch Guition (ESP32-P4, 1280 by 800) on 2026-12-12, before and after: a tile of two by
two cells 20 and 14 ms a frame, the cover's own card over the whole glass 210 and 75 ms in Window, 220 and 100 ms in
Almost real. A window on a card starts and ends on an even pixel, and its number is no wider than its words: otherwise
LVGL draws the card under all of it with every frame, 23 ms on that glass.

## The files

| File | What it is |
| --- | --- |
| `cover_look.h` | The kinds, sides and styles, and what each does by itself. Pure. |
| `cover_motion.h` | The springs, the hem and the finger. Pure. |
| `cover_scene.h` | The picture of a window, pixel by pixel. Pure. |
| `module_cover_window.h`, `.cpp` | The module that keeps that picture and gives it to LVGL (docs/MODULES.md). |
| `cover_view_lvgl.h`, `cover_view.cpp` | One cover on the glass: draws it flat or as a window, its handles, and takes the finger. The cover's own card is drawn there too. A unit of its own for the Xtensa literal range (docs/RELEASING.md). |
| `cover_travel.h` | What a command shows until Home Assistant agrees (docs/OPTIMISTIC.md). |

The colours are roles of `theme.h`: the interface's own for the flat style and the handle, `theme::scene` for the wall,
the window and the light outside, `theme::fabric` for a cloth.

The editor draws none of it itself. A cover's card in the editor is the one its firmware preview draws, like every
card (`TileFace.vue`, docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards"); until that is there the card waits
with its name. `web/src/model/cover-look.ts` has only the rules the inspector needs
to say what Automatic comes to.

## Adding a kind, a side or a style

1. `catalogue/cover.yaml`, `drawn`: the word, and for a kind its sides with its usual one first. Run
   `tools/generate_catalogue.py`.
2. `cover_look.h`: the same word and its rule. `tests/test_cover_window.py` compares the two.
3. `cover_scene.h`: how it is drawn. The host render shows every kind in every style:
   `tools/render/run.py guition --only cover`.
4. The texts: `editor.tile.cover` in `screen_manager/translations`.

## What proves it

- `tests/test_cover_look.cpp`, `tests/test_cover_motion.cpp`, `tests/test_cover_scene.cpp`: the rules, the movement and
  the picture, without a screen, also that slats alone, shut, close their window to its last row.
- `tests/test_tall_tile.cpp`: where a window goes on a tile of every size, the slats' window alone too.
- `tests/test_cover_window.py`: the choices against the firmware, what a layout keeps, and which boards have the module.
- `web/wasm/test_cover_window.mjs`: a finger on a cover in the editor's own firmware.
- `tools/render/run.py <board> --only cover`: the pictures of every kind, card and bar, and a finger of software that
  drags, taps, lets go, is taken away and takes the cover over on its way, with what the screen sent each time.
  `COVER_ONLY=turns` draws a blind that only turns its slats, on its tiles and its card, in every style.
- `web/tests/cover-look.spec.ts`: what the editor's Cover section offers, a blind that only turns its slats too.
