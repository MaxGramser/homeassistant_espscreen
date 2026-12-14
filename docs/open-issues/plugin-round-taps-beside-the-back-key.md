# The host render's plugin round ends at "on_back opened the card"

## The symptom

`tools/render/run.py <variant> --plugin tests/fixtures/plugins/host_probe` stops with `RuntimeError: on_back opened the
card: nothing after 10 s`. The step opens the host probe's "closer" card in its mode `back_opens`, taps the card's back key
and waits for the card that `on_back()` opens in its place. Everything before it passes. The steps after it do not run, so
the round proves less than it did.

## What we know

- 2026-12-12, ESPHome 2026.11.1: it stops there on the Guition 4-inch (480 x 480) and on the CYD, every time. On the
  Guition the round of dev 8c4fbf65 (`run.py` as it was there) stops at the same step as the one with 75175c1e's checks in it.
- The probe says where it thinks the back key is: `closer back_key x=239 y=41`, and the finger lands at 238,40. That is the
  middle of a glass 480 px wide; a card's back key stands at its left.
- The log shows the press and nothing after it: `closer back`, the first line of `on_back()`, never comes. So the card was
  not asked, rather than that it answered wrongly.
- The probe takes "the first child of the card's root" for the back key (`host_probe.cpp`, `ProbeCloser::on_tick`). Since
  76a4725b (2026-12-04) the top bar of a tile's card is one capsule, with its keys in or on it.

## Ruled out

- 75175c1e (the page dots' key, and a quick drag on a plugin's dial): the same stop without it.

## Candidates

1. The probe measures the capsule and not the back key, so the tap lands on the middle of the bar, where there is no key: a
   fault of the test and not of the firmware. The place it reports fits this exactly.
2. `on_back()` is not called any more from the capsule's back key. Nothing points at it, but no check proves the opposite
   while this one is down.

## The deciding experiment

Have the probe report the centre of the back key itself (the clickable part at the left of the bar), and run the round on
the Guition and the CYD. `closer back` in the log and the round going on is candidate 1. Then look when the round last
passed, since every step after this one went unchecked from that day on.

## Pointers

- `tests/fixtures/plugins/host_probe/components/host_probe/host_probe.cpp`: `ProbeCloser`, the line `closer back_key`.
- `tools/render/run.py`, `plugin_round()`: `back()`, right after the mode `close_in_theme`.
- `components/smart_display/plugin_host.cpp`: the card's top bar (`detail_bar`) and its back key.

## Solved

2026-12-13: candidate 1. The probe now reports the first part of the card's root that takes a press, which is the back key,
and the round runs to its end on the Guition (10 page checks). Every step after it passed, the popup's among them.
