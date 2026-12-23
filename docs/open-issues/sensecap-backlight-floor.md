# The SenseCAP Indicator's lowest light is bright

## The symptom

Beside a bed, in the dark, the SenseCAP Indicator D1 (GX panel) is too bright at its lowest light: 5 % in standby looks
much brighter than 10 % does on the other boards, where it is hardly seen.

## What we know

Seen by eye on one unit on 2026-12-13, firmware 0.77.1, in a dark room, with two sliders in the screen's own YAML that
wrote the PWM output (GPIO45) and its frequency directly, past the light's gamma:

| Frequency | Share of the light asked for | Seen |
|---|---|---|
| 100 Hz (ours) | 0.02 %, what a brightness of 5 % asks with the light's gamma of 2.8 | bright, as always |
| 5 kHz (Seeed's own firmware) | 1 % | a little darker than that |
| 5 kHz | 0.15 % | still too bright |
| 1, 5, 20 and 40 kHz in turn | 0.4 % | hardly any difference, all too bright |

- With the standby brightness itself, at our 100 Hz, on 2026-12-14: 1 and 2 % are off, 3 and 4 % look the same as each
  other, and 5 % is the bright one of the symptom. At 3 % a pulse is about half a microsecond and comes in most periods;
  at 2 % in about a third of them, some 30 a second.
- So the light goes from off to its floor in one step, and the driver seems to have a floor of its own.
- Our 100 Hz comes from ESPHome's page for the board, which gives no reason for it. Seeed's firmware runs 5 kHz, a duty
  in plain percent and never less than 1 %.
- Seeed publishes no schematic we could find, so the driver chip and the range of its dim input are not known.

## Ruled out

- The setting, the standby's level and the gamma: the sliders wrote the output itself.
- The frequency alone, between 1 and 40 kHz.

## Not wanted

A black pane over the picture did make the clock darker on the glass (80 % gave the digits 40 of 255). The maintainer
does not want it: white stays white and black stays black, and black keeps its glow anyway.

## Candidates

- A driver that takes the PWM as an analog level and has a lowest current of its own. Then no software goes under it.
- A driver that stays on for a while after every pulse. The steps of 2026-12-14 fit it: pulses 10 ms apart keep it lit
  and fewer leave it dark. Then bursts at 100 Hz or more change nothing and slower ones would flicker, so this is no
  way under the floor either.

## The deciding experiment

The marking of the driver chip beside the display connector, and its datasheet: whether it has a dim input of another
kind, or a resistor that sets its current.

Until then the light stays as it was. Standby brightness at 0 % turns the glass off, and a touch wakes it.
