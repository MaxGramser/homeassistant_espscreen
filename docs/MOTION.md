# Motion

`components/smart_display/screen_motion.h` is the one layer the UI asks for anything that moves, or that changes the whole
glass. A card, the Dock or a plugin says what happens, and the layer picks how this screen does it. Nothing outside it
writes a dim, a release or a change of the whole glass by hand.

## Why a layer

LVGL keeps no picture of what it drew. To put a dim over a page, or to take a screensaver off it, it draws every tile
again, strip by strip, and on a large glass that shows as a wipe from one edge to the other. A phone moves layers it
already has; a screen here has one frame buffer and a CPU. So each block below is a way to get the same result without
drawing the page again, or without the drawing being seen.

## The hard rule

A screen has motion only when `hw::caps().motion` is true (`hw.h`): a full-tier screen (8 MB of flash or more) whose
frame buffer a task may write (`glass::direct()`), on a glass that is not still (`glass_kind::still()`, which
`hw.cpp` hands the record). That is every ESP32-P4 board and the ESP32-S3 boards with an RGB panel and pictures. A
lite screen, the CYD first, never has it, and neither does a board that draws over SPI or a glass of ink.

The same calls work on every screen. Without motion they do what the code did before: LVGL shows and hides the
overlay, and a change is made at once. No caller asks which kind of screen it is on, and a new board takes its side of
the rule from its hardware, with no line in its board file.

## The blocks

| Call | What it does with motion | Without |
|---|---|---|
| `screen_motion::show(over, card)`, `screen_motion::hide(over, card)` | LVGL finishes what it still had to draw, the card is drawn first and whole, then the page dims around it on the glass itself; the way back in the same order | LVGL shows or hides `over` |
| `screen_motion::dim(over, opa, keep, on)` | The dim alone, all of the glass but `keep`, for an overlay that moves its own part; the caller tells LVGL inside `screen_motion::quietly` | Returns false; the caller sets the style |
| `screen_motion::settle(obj, set, from, to, speed, full, shortest, longest)` | What a finger let go travels on at the finger's speed and comes to rest | The same: it is plain LVGL |
| `dissolve::run(part, within, ms, change)` | One picture mixes into the next on the glass itself (below, "A dissolve"); on the ESP32-P4 alone | `change` is made at once |
| `screen_motion::start(anim)` | LVGL's own `lv_anim_start` | The same, except on a still glass (below) |

## A still glass

The other end of the same rule: a glass of ink prints, and a print takes a part of a second, so nothing on it moves
(`glass_kind::still()`, docs/PAPER.md, "A still glass"). `screen_motion::still()` is where the firmware asks.
`screen_motion::start()` starts an animation the way the glass does it: on a still glass one that would run for ever
is left standing as it was made, one that would end stands at its end at once with its last call made, and one that
goes there and back rests where it began. An animation that keeps time for something, such as a key held long enough,
is not motion and keeps LVGL's own call. Whoever draws again by itself, once a frame or once a second, asks `still()`
and does it at a pace a print keeps up with (`still_glass.h`) or not at all.

## A tile that waits

A tile whose device has not been heard of a second after a finger asked something of it breathes with its icon: down to
40 % and back in 1.6 seconds, eased both ways, for as long as it waits, and in 200 ms up to the whole colour once
something is heard (`wait_sign_lvgl.h`; docs/OPTIMISTIC.md, "The wait"). It is a style animation of one small part, so
every board has it, the CYD too, and nothing of the tile but the icon is drawn again. A value that has to go back glides
there in 300 ms (`slider_follow`).

## A dissolve

`dissolve.h` lets an opaque part of the glass, a photo in its place, go over into its next look. LVGL would draw both
photos again for every step, 65 to 100 ms each on a 4.3-inch glass; here a step is one mix, by the ESP32-P4's PPA
or by an ESP32-S3's CPU (`picture_mix.h`).

1. The look on the glass is read from the frame buffer. The change is made with LVGL told quietly, and the next look is
   drawn beside the glass (a snapshot of the object that holds the part, so a clock over the photo goes along) and turned
   as the panel is: 44 ms on a Guition 4.3, once.
2. Every step mixes the two straight into the frame buffer (`picture_engine::mix`), under the glass's lock.
3. The last step is the next look to the bit, so the glass holds what LVGL thinks it holds.

It takes two pictures of PSRAM while it runs (1.5 MB on a 4.3-inch glass, 4 MB on a 10-inch) and a third for a moment, and
leaves 2 MB free (half a MB on an ESP32-S3), or the change is made at once.

**Only what is to be seen.** The steps go past LVGL, so a part with something over it that `within` does not hold, a page under
a screensaver or an alert, changes at once (`covered`).

**LVGL counts.** It is told of the change with its invalidation off, in pairs, and only when there is room for the two looks:
one "on" too many stays for good, and every quiet change of the firmware after it would draw. The area LVGL asks a driver
about while it renders (`get_max_row`) is no change and is left alone.

**What comes between.** What LVGL wants to draw within the rectangle meanwhile, a name that rolls on the page under a
screensaver or the clock's next minute, waits for the end and is drawn then. It ends at the next step, and LVGL draws the
whole rectangle, when something comes over the photo, when it moves or goes, when a stream takes the glass or the screen
goes dark. `screen_motion::show` and `dim` finish it first. Only an object's place counts as coming over it, never its
words (`laid_over`).

Measured on a Guition 4.3 (480 x 800, 2026-12-12): 44 steps in 1.2 s, 10 ms each and 10.4 at most, and the panel never ran
dry. On a Guition 4848S040 (ESP32-S3, 480 x 480): about 15 steps, 64 ms each. Not yet measured on a 10-inch glass; a glass that is
turned changes at once on an ESP32-S3, whose engine does not turn.

Who uses it: the photos of the SD card on a plugin's place (`ui::dissolve`, docs/SD_CARD.md).

## A line that rolls

A text wider than its room rolls by instead of ending in dots: round and round, with a pause to read it, easing in and
out, and fading at both sides into the colour it stands on. A text that fits stands still, and on a still glass a long
one ends in dots. One header does it for every part, `rolling_line.h`:

| Call | What it does |
|---|---|
| `rolling_line::roll(label)` | The label rolls whenever its text is wider than it, from now on, also after a new text. Its soft ends take the plain colour LVGL draws under it; over a picture, a gradient or a part that covers it half, it keeps a clean cut |
| `rolling_line::roll(label, Roll().when(ready))` | Dots until `ready` (a picture still on its way under it), rolling from a later call with true |
| `rolling_line::roll(label, Roll().at_glance())` | LVGL's own pace, no pause to read |
| `rolling_line::roll(label, Roll().ends(my_edges))` | Its own rule for what it stands on: `my_edges` calls `rolling_line::edges(e, find)` |

Who uses it: a tile's name and second line and a player's title (the cards' `marquee()`, whose ends know the card's
own picture), the line under a ring of the console (`spot_view.cpp`), a plugin's line (`ui::marquee`), and the name and the state in the top bar of every page a tap opens
(`detail_bar.h`). A new part with a line that may be too long calls `roll()` once after it sets the label's size.

## An icon that moves

A thermostat's mode, its fan and a robot vacuum show that they are at work by moving (`module_living_icons.cpp`, the
module living_icons, so only on a board with 8 MB of flash or more). The rule of the drawing is what makes it calm: **the icon
is the first drawing, and the 24 after it are the same icon**. Same outline, same one colour, nothing added: no second
tone, no glow, no sparks. The last one is the icon again, so it starts and stops without a jump, and at rest the glass
shows the font's own letter.

| Icon | What moves | A round |
|---|---|---|
| Heat | The flame breathes in two uneven beats: its foot stands, the body draws in 8 % in width and 12 % in height, the hole in it 27 % | 2.0 s |
| Cool | The six arms draw in and grow out again, one after the other | 3.8 s |
| Auto | The dial's arc runs back a little and looks for its place | 6 s |
| Dry | The drop grows long, lets go and falls while the next one swells | 3.4 s |
| Fan, and the fan of an A/C icon | It turns, gathers speed and runs out to where it looks as it did | 4.8 s and 8.6 s |
| Heat/cool | The sun's rays and the flake take turns | 3.6 s |
| Robot vacuum | It stays in the middle of its disc and looks around | 6.2 s |

**When.** While it works: what Home Assistant says it does (`hvac_action`), and for a device that does not say, the mode it
is in (`tile_controls::at_work`). A room at its temperature has a still flame. One thing moves on a tile: where a bar of
modes shows the one at work, the tile's own icon stands.

**The pill** of the chosen mode slides along the bar to the mode that was tapped, on a spring that stops at its place and
not past it, and each icon turns white as it comes under it.

**What it costs.** Outlines of 1.6 KB for eight icons (`living_icon_shapes.h`, read from the icon font), drawn into a picture of
the icon's own size 30 times a second, and only that square is sent. Nothing of it runs off the glass, under an open card or
at rest. A glass of ink has none of it, and in the editor a page nobody points at shows every icon at its first drawing
(`screen_motion::held`).

To give another icon movement: its outline in `living_icon_shapes.h`, its glyph in `kind_of`, its parts' movement in
`place` (or poses of its own), and `tests/test_living_icon.cpp` then asks that it begins and ends on the icon, moves in
small steps and adds nothing.

## What each block rests on

- **The dim** is `glass::veil`: every pixel in the frame buffer mixed with the scrim's colour, to the bit what LVGL
  draws for the same layer (`glass::veiled` copies `lv_color_16_16_mix`). On a reTerminal D1001 a veiled page compared
  with LVGL's own redraw of it differed in 0 of 1,024,000 pixels (2026-11-10). It takes 36 ms for 800 x 1280, more
  than the 17 ms of a frame, and the memory is the limit: a second core gave nothing. So it goes through the glass in
  four passes of every fourth row, and what shows on the way is a dim that deepens evenly. It never runs while a
  stream writes the glass or while LVGL is paused; then the overlay comes the plain way.
- **The card first.** A card drawn after its dim comes in pieces of it. `show` has LVGL draw the card at once, then
  dims around it; `hide` takes the card off first, then brightens the page.
  What the dim keeps off is the area LVGL draws for the card, which is the card's place through the display's own
  rounding (ESPHome's `draw_rounding`, two pixels by default): a card on an odd pixel has a rim of a pixel that LVGL
  drew, dim and all, and with the card's bare place kept the veil dimmed that rim twice, a dark line around the card.
  Read back from a Guition 10.1's frame buffer with `glass_part` (2026-11-22): one pixel wide on two sides of an
  alert, gone with the rounded room.
  Only the card is drawn there (`draw_only`): `lv_refr_now` runs every animation first, and a moving icon on the page
  then came along under the scrim, was dimmed again by the veil, and stood as a dark block beside the card.
- **The release** is `sheet_motion.h`: a cubic that starts at the finger's speed and ends at rest, never past its
  place, in a time between a shortest and a longest that follows the way left.

- **The main loop** takes no rest while something moves (`hurry`, which `start` calls for every movement of at most a
  second). ESPHome's loop rests until 16 ms after it began and LVGL draws every 16 ms, so a round that came a hair
  early left the drawing to the next. Measured on a D1001 with the Dock's patch, 12 page turns each: 33 to 46 drawings a
  second before, 58 to 64 after, on a panel of 67 Hz. One drawing took 5 ms on average, 16 at most.

## Who uses it

The Dock (`dim`, `settle`), and alerts, plugin popups and the modes of a console's instrument (`show`, `hide`). What
moves on the Dock itself, its pages under a finger and the patch that glides to the page on the glass, has its rules in
`dock_motion.h`; the patch leaves once the new page is on the glass, so none of its way is lost to drawing it. Each time it has moved
the log says how even that was (`dock: moved in 22 drawings over 360 ms, 61 a second, longest wait 28 ms, drawing 115 ms
(most 13)`). What
moves on an instrument itself (a flame, a fan, the bars of music) stands still where motion rests (`rests`).

The screensaver does not: a finger on it takes it off at once, the light comes up without a fade and the page is drawn
in sight, on every board. Drawing the page behind a dark backlight first (a block `cut`, until 2026-11) hid the
drawing but kept the glass black for as long as it took, and waited for the finger to lift, which read as a tap that
was not heard. An answer the moment the finger lands is worth more here than a page that arrives whole.

## Adding a block or a user

A new overlay calls `show` and `hide` and is done. A new kind of motion gets a block here, with its plain way for a
screen without motion in the same function, and a line in the table above. If it needs a fact about the hardware, that
fact goes into `hw::Caps`, never into the caller. Measure on real glass before it ships, and write the number here.

## Places a change touches

`screen_motion.h`, `dissolve.h` and `dissolve.cpp`, `picture_engine.h` (`mix`), `glass.h` and `glass_core.cpp` (the veil), `sheet_motion.h`, `rolling_line.h` (a line that rolls), `hw.h` and `hw.cpp` (the rule),
`tests/test_sheet_motion.cpp`, `tests/test_hw.cpp`, this document, and docs/ARCHITECTURE.md when a rule changes.
