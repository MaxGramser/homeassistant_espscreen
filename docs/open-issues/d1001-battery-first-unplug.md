# The reTerminal D1001's level comes too early after a start on the charger

Open since 2026-12-28 (firmware 0.83.0, ESPHome 2026.11.1). The cause is read in the code; the repair is not built.

## The symptom

A D1001 that started while it charged gave its first battery level 43 seconds after it was unplugged, where
`packages/features/battery-settles.yaml` waits two minutes for the cell to settle. The level began too high and fell
fast in the first minutes. Nothing crashes, and the screen keeps working.

## What we know

Measured on one D1001 on 2026-12-28, from Home Assistant's history (Dutch time). It started at about 12:14 on the
charger, was unplugged at 12:16:58 and plugged in again at 12:25:40.

| Time | After unplugging | Voltage | Level |
|---|---|---|---|
| 12:17:41 | 0:43 | 3.676 V | 28.1 % |
| 12:18:41 | 1:43 | 3.648 V | 23.6 % |
| 12:19:41 | 2:43 | 3.630 V | 21.4 % |
| 12:20:41 | 3:43 | 3.618 V | 19.9 % |
| 12:21:41 | 4:43 | 3.602 V | 18.7 % |
| 12:22:41 | 5:43 | 3.590 V | 17.8 % |
| 12:23:41 | 6:43 | 3.578 V | 16.8 % |
| 12:24:41 | 7:43 | 3.564 V | 15.8 % |

- From the third minute it falls about 13 mV a minute, near the 12 mV of the bench (docs/RETERMINALD1001.md). The
  first two readings should not have been there.
- While it charges the level and the voltage read unknown. That is meant, and not part of this.

## The cause, read in the code

`board_battery_charging` starts the wait in its `on_state`, when its static `was` is true: it charged before. ESPHome
does not call `on_state` for a binary sensor's first state unless `trigger_on_initial_state` is set
(`StatefulEntityBase` in `esphome/core/entity_base.h`; the default is false). After a start on the charger `was` is
therefore still false, and the first unplugging skips the wait. The next charge sets it, so from the second time on the
wait should be there. That second time was not measured.

## The proposed repair

`trigger_on_initial_state: true` on `board_battery_charging`. A start on the charger then sets `was`; a start on the
battery leaves it false, and measures at once as it does now. Only the D1001 includes this file.

## The deciding experiment

On a D1001 with the repair: start it on the charger, unplug it, and read the history. The first level should come no
sooner than two minutes after unplugging. Then plug it in, unplug it again and look for the same wait, and start it once
on the battery: the level should come within about a minute.

## Pointers

- `packages/features/battery-settles.yaml`: `board_battery_charging`, `board_battery_measure`.
- `docs/RETERMINALD1001.md` and `docs/BATTERY.md`, "While it charges": why it waits.
