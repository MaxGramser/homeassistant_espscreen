# The energy card's coloured words print as a raster on ink

## The symptom

On an e-paper board (reTerminal Sticky, host render, two inks, 2026-12-03) the energy card over the whole page prints
the grid's and the battery's power ("1.2 kW", "1.5 kW") and the arrows beside them as a raster, the battery's so light that
it can hardly be read. The ink audit of the host render fails it.

## What we know

- The four faults are the same on c74e8dc0 and on 821f4395, so they are older than the press on a drawn part. No round
  rendered the energy card on ink before: `tools/render/energy_tiles.py` runs on lit glass, and `--only press` judges
  only the press there (it leaves the card's own picture out on ink).
- Only the words in a source's own colour are hit (the grid's returned power and the battery's); those in ink are whole.
  The circles' lines and the flow lines are rasters too, which the audit does not judge.

## Ruled out

The press's shade: the picture is taken at rest.

## Candidates

A paint of `energy_card.h` that keeps Home Assistant's colour for a word. On ink a word is ink (`theme::line` and the
parts of `theme_parts.h` do that elsewhere).

## The deciding experiment

Give the words' paint the ink form and render the card on ink, whole page and smaller, with the audit on: take the
`if not self.build.inks` before `press-energy` in `tools/render/run.py` away, or run the energy round on a paper board.

## Pointers

`energy_card.h` (`Paint`), `energy_view.cpp` (where a paint becomes a colour), docs/GLASS_KINDS.md, `tools/render/ink_audit.py`.
