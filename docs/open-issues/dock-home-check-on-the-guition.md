# The Dock's way home fails its host render check on the 4-inch Guition

## The symptom

`tools/render/run.py guition --only dock` ends with `dock: a second swipe up did not leave page 1 as it was, Dock
closed` and reports the variant as FAIL. The check (`run.py`, the Dock round, its last step) opens the Dock on page 2
with a swipe up, swipes up once more over it, which goes home, and compares page 1 with the picture taken before the
round, byte for byte. Every other step of the Dock round passes before it: the drawer opens, closes by a tap above it,
by a drag down and from the page dots, and leaves page 1 as it was each time.

## What we know

- 2026-12-11, on main 78516b43 (release 0.4.118, firmware 0.74.0) and on 14e73d83 (release 0.4.119, firmware 0.75.0),
  ESPHome 2026.11.1, the Guition 4-inch (480 x 480, two columns and three rows): it fails every time, three runs on
  0.4.119 and one on 0.4.118. The 2.8-inch CYD and the 10.1-inch Guition pass the same round in the render sample.
- The line the check waits for, `edge swipe up over the Dock: back home`, arrives, and page 1 is shown (`page_done(0)`):
  the screen goes home. What differs is the picture of page 1 after it, half a second later.
- The demo layout the round runs on has no button tile and no word clock, the two things 0.4.119 changed.
- When it started is not known: no bisect was run, and the picture the check compares is not kept (`keep=False`).

## Ruled out

- Release 0.4.119 (the button tile's low edge and text size, the word clock): the check fails the same on 0.4.118.

## Candidates

- Something on page 1 that still moves half a second after the page comes back: a rolling name in its reading pause,
  a card's own animation, or the page bar's dots.
- A part of the Dock left on the glass, or the page bar not yet back, on a glass this small, where the drawer covers
  most of the page.
- The check's own pace: the other steps wait 0.5 s too, but this is the only one that turns a page first.

## The deciding experiment

Keep both pictures (`keep=True` for `_dock-home` and the picture before the round) and compare them: the rows that
differ say which part of the page it is. Then the same round with a second's wait instead of half a second says
whether it is time or a part that stays.

## Pointers

- `tools/render/run.py`, `dock()`: the round and its checks.
- `components/smart_display/module_dock.h`: the Dock, its way home over a second swipe up.

## 2026-12-12: it is the edge of the analog clock, one step of colour

Both pictures were kept, on dev 8c4fbf65 and on the same tree with the change of the page dots' key (75175c1e), each a
full round of `tools/render/run.py guition`. They differ the same way on both: 212 pixels, all within 23,63 to 225,166,
the room of the analog clock on page 1, and no channel by more than 1 of 255. To the eye the pictures are the same. So the
Dock leaves nothing behind, the page bar is back, and nothing is still moving across the page: the first two candidates
are out.

What is left is why the clock's antialiased hands or marks come out one step different after the way home. The candidate
is a clock drawn in another order or in other parts of the draw buffer, which rounds its edges the other way; that was not
looked into. Two things decide: the same comparison with the clock tile taken out of the demo's page 1 (it should pass),
and one whole redraw of page 1 (`lv_obj_invalidate` of the screen) before each of the two pictures (the same picture then
means it is the order of drawing). If it is, the check may allow a difference of 1 in a channel, here and in the Dock
round's other comparisons, and nothing in the firmware has to change.
