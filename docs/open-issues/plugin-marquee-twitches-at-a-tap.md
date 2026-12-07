# A plugin's rolling line twitches now and then when a key is pressed

## The symptom

On a Guition 10.1 (dev 8edf547e, plugin API 0.31, 2026-12-03) a plugin tile had a title that rolls (`ui::marquee`) above
a key that wishes. Seen by eye: now and then, when the key is pressed, the title above it twitches a little. The page is
smooth otherwise, and the wish itself shows at once.

## What we know

- It is not the page being slow. A round trip of the native API (one pass of the main loop answers it), nothing else
  attached, Debug mode off, over a minute a page: the page with the rolling titles 6 ms median, 20 and 21 ms p90, 109
  and 99 ms p99 in two runs; two other pages 5 and 6 ms, 15 and 16 ms, 98 and 101 ms.
- While another client read whole frames of the glass through temporary test actions, the same round trip was about
  250 ms, up to 1.2 s, on every page alike, and the page was seen at two or three frames a second. That was the reader,
  not the rolling line: measure with nothing attached.
- Not measured: LVGL's frame time. `glass_burst` gave no times with Debug mode off (no log lines came).

## Ruled out

Nothing about the twitch itself.

## Candidates

1. The passes of a tap hold the main loop for a frame or two (the touch, the wish, the tile drawn again with `on_state`,
   the action), and the roll, which follows the clock, makes up for it in one step.
2. The plugin's `on_state` sets a value of the rolling label again (its text or its size), and LVGL starts or moves the
   roll: `ui::set_text` skips an equal text, `lv_obj_set_width` does not stand in that path in the test plugin.
3. The screen squeezes work while a finger is on the glass (`pressure.h`), or the soft ends are drawn for one frame in
   another ground than the next (`line_ground` in `plugin_host.cpp`).

## The deciding experiment

A plugin tile with a rolling title and a key: read the label's offset (`lv_label_t::offset.x`) and the time at every
`LV_EVENT_REFR_READY` for two seconds around a press. One larger step after a longer gap is candidate 1; an offset that
goes back is candidate 2; even steps while the eye sees it is candidate 3. Then the same beside a tile of Tessera's own
with a long name, whose `marquee()` is the same code.

## Pointers

`marquee()`, `marquee_ease()` and `roll_edges()` in `media_card_lvgl.h`, `line_ground()` and `ui::marquee` in
`plugin_host.cpp`, `wish_show()` in `optimistic_lvgl.h`.

## Solved

2026-12-03, on the host. A press changes the card's style, which refreshes every child's; LVGL's label then makes its
scroll animation anew at the old time but on its even pace, and its offset stands there for one frame until
`marquee_ease` puts the curve back: -171 became -206 of -517 in the plugin round's check. `marquee_ease` now sets the offset
too, in the same frame. It was none of the candidates above, and not only a plugin's line: a tile of Tessera's own with a
rolling name has the same code. Not yet seen on glass.
