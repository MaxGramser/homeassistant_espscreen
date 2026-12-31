# A finger's change, shown at once

When a finger changes something on a screen, the screen shows the new value at once and squares it with Home Assistant
afterwards. It never waits for Home Assistant before the glass moves, and it never keeps showing a value Home Assistant
did not take. This document is the rule for every control in the firmware that changes a value of an entity, and the
recipe for adding one.

There are two reasons to show a value before Home Assistant confirms it:

1. **Repeated input.** Four taps on + take a thermostat from 16 to 20 degrees. Each tap moves the number at once, and
   only the last value goes out, once the finger rests: a **step**.
2. **Feel.** A speaker takes a second or two to start playing. The play key turns into a pause key the moment it is
   touched, so the screen says it heard you, and the action goes out at that same moment: a **choice**.

Both are one mechanism, the **wish**, in `components/smart_display/optimistic.h`, with its tests in
`tests/test_optimistic.cpp`.

## Home Assistant is the reference

The rules copy what Home Assistant's own frontend does between a tap and the new state:

| Home Assistant | What it does | Here |
|---|---|---|
| `ha-entity-toggle.ts` | flips the switch at once; if no new state came two seconds after the call returned, flips it back | the same, after `NO_RESPONSE` (10 s) and with words ("The wait") |
| `hui-mode-select-card-feature-base.ts` (modes, options) | shows the chosen mode at once; puts the old one back when the call fails | a refusal reverts at once |
| `ha-state-control-lock-toggle.ts` | the same for a lock's toggle | the word for being on the way, never the end ("A command to a device") |
| `ha-state-control-climate-temperature.ts` | moves the target with each press, sends the last one after a pause (debounce) | a step's quiet |
| `more-info-media_player.ts` | volume slider sends after a short pause while it is dragged | a step's quiet |
| `ha-control-slider.ts` | the slider stays where it was let go until a new state arrives | it stays until the device is at rest ("A level on its way") |
| any of them | a new state from Home Assistant replaces what the control shows | Home Assistant decides |

Home Assistant's frontend shows play, pause, shuffle, repeat and mute only after the player reports them. The screen
goes one step further and shows them at once too, with the same rules as a toggle, because a speaker is often slow to
answer.

## The rules of a wish

A wish is one wanted value of one field of one entity (`optimistic::Field`). Its life:

1. **Shown at once.** The value is written into every tile and the open card of the entity. A card that paints itself
   (docs/CARD_PARTS.md) changes only the parts that show the value, in the same frame as the finger; another card is
   built again. Nothing greys out, nothing covers the tile, and the next tap is accepted.
2. **Out.** A choice goes out at the moment of the tap, so a fast Home Assistant is never held back. One action of a
   wish is on its way at a time: taps that come while it is (five fast taps on play) only change what is wished, and
   when Home Assistant has taken the one on its way (its answer, or its report of the value) the last wish goes out,
   and nothing when it is what was sent already. A fast Home Assistant gets nearly every tap, a slow device a whole
   burst as one action, without a timer that guesses. Where Home Assistant gives no answers the next one goes
   `NEXT_UNWATCHED` (400 ms) after the one before. A level says where to go, so each value it is let go at goes out at
   once, also while the one before is on its way, as Home Assistant's own slider does. A step (`quiet` in `optimistic::want`) instead goes out once the
   finger rested that long, as Home Assistant's target temperature waits a second for the last press.
3. **Sent.** The action asks Home Assistant for an answer where it can (`watch_call`). A device nothing is
   heard of for `SLOW_SHOW` (1 s) makes the tile's icon breathe ("The wait"); the wished value stays. A device that
   answers in time never shows it.
4. **Squared** by whatever comes first:
   - Home Assistant reports the wished value: the wish ends. This is the normal case.
   - Home Assistant reports the value from before the tap: that message left before the action arrived (a Hue room
     reports its lamps first and itself a second later). The wish stays in front.
   - Home Assistant reports any other value: the wish ends and that value shows. A fan that only knows three speeds
     took the nearest one; Home Assistant decides. A level is the exception: what it reports on its way is no answer
     ("A level on its way").
   - Home Assistant refuses the action: the old value comes back at once, and the tile says "Refused" for a moment.
   - Nothing is heard of the value for `NO_RESPONSE` (10 s), whether Home Assistant said "it worked" or nothing at all:
     the old value comes back and the tile says "No response" ("The wait"). Where Home Assistant did not even answer
     (the screen may not perform actions) the screen explains why once, as for any tap.
5. **A refusal ends the burst**: the value from before the first tap comes back, and what was wished after it is
   dropped.

The wish changes the value and what the screen draws from it (a switch's colour, a play key, a progress bar). The icon
Home Assistant gives a tile for a state comes with Home Assistant's next report: it depends on the integration and on
icons Home Assistant answers at runtime, so the screen never keeps a table of its own to guess it.

A control that wishes takes every clean tap (`allowed_wish`, the -/+ keys' guard): the wish folds a burst into one
action, so only a bounce of the same key within 150 ms is dropped. A control that is no wish keeps the 600 ms guard
against a second tap.

What a wish never does: guess a value the screen cannot know. That a lock is open, the next track's title, the mode a
thermostat returns to when it is switched on, the state of a player after power on. Where the screen knows what the device
was told, it says that ("A command to a device"); the rest waits for Home Assistant, and the tile's icon breathes when
that takes longer than a second (`Tile::begin`).

## A command to a device

A lock, a robot vacuum, a timer and a player's track are told to do something, and only they can say what came of it. The
screen shows at once what they were told, in Home Assistant's own word for being on the way, and squares that as any wish.
Which word belongs to which action is one table, `tile_controls::meant`, and every control, card and tap goes through one
function, `command(t, service)`: a wish where the table has a word, an ordinary action where it does not.

| Told | Shown at once | Ends with |
|---|---|---|
| `lock.lock`, `lock.unlock`, `lock.open` | Locking, Unlocking, Opening | the lock's next state. Still the old one after ten seconds: "No response", also where Home Assistant said "it worked", since a door that stayed shut is what matters. Opening ends quietly after 5 s (`QUIET_END`): a latch is back before anyone reads its state. A lock whose state Home Assistant only assumes gets no word |
| `vacuum.start`, `vacuum.clean_area` | Starting... | any other state. A robot has a minute once Home Assistant passed the command on (`ROBOT_PATIENCE`): it is asked how it is twice a minute, and a Roborock S8 took 29 s |
| `vacuum.pause`, `vacuum.stop`, `vacuum.return_to_base` | Paused, Idle, Returning | that state, or one it cannot be on the way from. Cleaning on for a while, or standing still before it drives home, is on the way (`half_way`) |
| `timer.start`, `timer.pause`, `timer.cancel` | the time runs, stands still, is gone | the timer's own state |
| next and previous track | the title, the artist and the cover fade to 40 % | as many tracks as there were taps came by (`Wish::tracks`), or the player named none for 2 s after the last (`TRACK_REST`), or 5 s after "it worked" (the last track of a list). Every tap goes out: three taps are three tracks |

On a glass of ink a track does not fade; its line says that it waits.

## A level on its way

A brightness, a colour, a volume, a speed: a device gets to a level on the way, and says so. Measured on a Zigbee lamp
on 2026-12-23, dragged from 53 % to 98 %: the screen's action reached Home Assistant at once, the lamp's integration
reported 250 of 255 after 0.2 s, then 234 after 1.7 s, a place in its fade, and 250 again after 2.2 s. The screen heard
the first of these 0.6 s after the finger let go. Shown as it came, the slider jumped back and forward again, as it does
in Home Assistant's own frontend.

So a level (`travels()` in `optimistic.h`) stays where the finger left it:

- **No value on the way shows.** Each new value the device reports only says that it is still moving (`moved_at`).
- **At rest it is squared.** Once the device reported nothing new for `REST` (3 s) the level it reported last shows: the
  wished one, or the place it stopped at when it did not get there, and the slider glides to it. The gaps between the
  reports of one fade were up to 1.6 s. A device that never rests (a lamp that runs through its colours) lets go after
  `LEVEL_CAP` (60 s).
- **Off is off.** A light or a fan switched off elsewhere while it was on its way shows as off at once.
- **The newest finger wins.** A lamp switched off is no longer on its way to the brightness it was dragged to, and a
  white shade ends a colour (`overrules()`).

A cover is the one level with a drawing of its own for the way ("A cover on its way").

## The wait

What a tile shows between a finger and its device:

| Moment | On the glass |
|---|---|
| The finger lets go | the new value, at once; it stays |
| 1 s, and nothing heard | the icon breathes softly (`wait_sign_lvgl.h`); every key and slider keeps working |
| The device is heard of | the breath ends in the whole colour |
| 3 s at rest on another level | the slider glides to where the device is |
| 10 s, and nothing heard | the breath ends, the old value comes back and the tile says "No response" |
| Home Assistant refuses | the old value at once, and "Refused" for four seconds |

"No response" stays until the device reports something or a finger asks again: it is news about the device, not about
the tap. A device that answers later than ten seconds is followed as any change. On a glass of ink nothing breathes: the
tile's second line says "Updating..." (docs/GLASS_KINDS.md, "What moves").

There is one sign, the same on every tile and card, and it never covers anything. A sheet with a spinner, which was
there before, says that the tile is out of order at the very moment the lamp is doing what was asked.

How others do it, for whoever wants to change this: Apple's Home shows only where an accessory goes, never the values on
the way, says "Updating..." while it waits and "No Response" about ten seconds later, when HomeKit gives an accessory
up. Android's device controls keep the new value and let the status text pulse (to 45 %, 500 ms each way) after 900 ms.
Home Assistant's frontend shows nothing while it waits and jumps with every report.

## On the console

An instrument of the console (`spot_view.cpp`, docs/PAGES.md) uses the same helpers as a tile and its card: `media_play`
for the tap on a player, `toggle_wish`, `commit_slider`, `climate_mode_wish`, `command`. It never sends an action of its
own for a value the screen can show. Most of a wish it shows by itself, since it is drawn from the tile. What a ring
cannot show it says under it, before the name where the two do not fit side by side (`told`): "No response" and
"Refused", a lock's second tap, a robot on its way to what it was told, and "Updating..." on a glass that keeps still.

- A player is its play key, also one that reports no volume; its ring then has nothing to turn.
- A light or a fan switched on, whose level only Home Assistant knows, lights its icon at once. The ring glides to the
  level when it is reported.
- A tap that is a wish takes every clean tap there too (`TileFace::tap_wishes`).
- A player that is off is asked to play without a wish: what it does then only the player knows.

## Using it

A control that changes a value calls one function (`optimistic_lvgl.h`):

```cpp
wish(t, optimistic::Field::OPTION, option, t.service("select_option"), "option", option);
```

- `t`: the tile that was touched. Every tile and the open card of `t.entity` show the value.
- `field` and `value`: what changes, in the field's own words (see the table below).
- `service`, `key`, `data`: the action that makes the value come true, built from what the tile shows now, so a second
  tap in a burst undoes the first. Toggles send `turn_on` or `turn_off`, never `toggle`, and a player's key sends
  `media_play` or `media_pause` where the player has them.
- `target` (optional): the entity the action goes to when it is not the tile's own (a Spotify tile that plays on a
  speaker, `media_entity(t)`).

A control never writes a value into the model itself, never calls `Tile::begin` for a value it wishes, and never keeps
a hold of its own. Helpers that already do it right: `toggle_wish` (on and off), `climate_mode_wish`, `climate_power`,
`key_press` (a key of a tile's key row or mode bar, through `tile_controls::wanted`) and the functions of a player's keys (`media_play`, `media_shuffle`, `media_repeat`).

### Parts of an entity

A field can belong to a part of the tile's entity: a lamp of a light group, a row of a light's effects page, a row of a
vacuum. The wish then names the part as its `item`, and the part is also the action's target:

```cpp
wish(group, optimistic::Field::LAMP_ON, "1", "light.turn_on", "", "", "", "light.desk_lamp");
```

Two lamps of one group are two wishes. The pages over a card (`group_page.h`, `effects_page.h`) call it through their
`wish` hook (`runtime_tiles::wish_part`, wired in `runtime_tiles::bind_pages`) and paint from the tile, which holds the wished
value; they keep no hold of their own. A value Home Assistant renders itself (a lamp's `hs_color` list) passes
`rendered`.

### On the glass at once

A wish writes its value into the tile and paints every tile and the open card of the entity. A card that paints itself
(docs/CARD_PARTS.md) changes only the parts that show the value, in a few milliseconds; another card is built again.

### A step

The -/+ of a thermostat, a water heater, a humidifier or a number calls `step_wish(t, direction)`: the number moves with
every tap and the last one goes out once the finger rested 700 ms (`plugin_wish::STEP_QUIET`). What a step from here is,
within the device's limits, is `tile_controls::stepped`. A held key asks `step_held()` and steps three times a second.

### The fields

| Field | Value | Read from and written to |
|---|---|---|
| `ON_OFF` | `on`, `off` | the state: lights, switches, input booleans, fans, automations, remotes, humidifiers |
| `BRIGHTNESS` | 0-255, `0` for off | a light's brightness, and on with it (its slider, sent as `brightness`) |
| `PERCENTAGE` | 0-100, `0` for off | a fan's speed, and on with it (its slider) |
| `OPTION` | the option | the state, with Home Assistant's word for it (`option_word`): select, input_select |
| `HVAC_MODE` | the mode | the state: climate, water_heater (also from the power key: `off`, and the one mode of a device that has one) |
| `AWAY_MODE` | `on`, `off` | a water heater's `away_mode` attribute |
| `HUMIDIFIER_MODE` | the mode | the humidifier's `mode` attribute |
| `FAN_MODE` | the fan mode | a thermostat's `fan_mode` |
| `SWING_MODE` | the swing mode | a thermostat's `swing_mode` |
| `ACTIVITY` | the activity, empty for off | a remote's activity and its state |
| `PLAYING` | `1`, `0` | a player's state (`playing` or `paused`); the progress bar stops or runs on from where it is |
| `SHUFFLE` | `1`, `0` | a player's shuffle |
| `REPEAT` | `off`, `all`, `one` | a player's repeat |
| `MUTED` | `1`, `0` | a player's mute |
| `LAMP_ON` | `1`, `0` | a lamp of a group (`item`: the lamp) |
| `LAMP_LEVEL` | 1-100, `0` for off | a lamp's brightness, and on or off with it |
| `LAMP_HUE` | 0-360 | a lamp's hue, at full saturation (sent as `hs_color`, rendered) |
| `LAMP_KELVIN` | kelvin | a lamp's white shade |
| `MEMBER_POSITION` | 0-100 | a cover of a cover group (`item`: the cover), its position |
| `MEMBER_TILT` | 0-100 | its slats' tilt |
| `EFFECT` | the effect | the effect a light runs |
| `ROW_OPTION` | the option | a select of the light's device (`item`: the select) |
| `ROW_NUMBER` | the number | a number of the light's device (`item`: the number) |
| `VACUUM_ROW` | the choice | a vacuum's mode, suction or water row (`item`: `m`, `s` or `w`) |
| `HUE` | 0-360 | a light's own colour at full saturation (its colour card) |
| `KELVIN` | kelvin | a light's own white shade (its colour card) |
| `PRESET` | `80\|k2700`, `60\|h280,41`, `30\|`; `0\|` for off | a light's brightness and white shade or colour at once (its presets, docs/LIGHT_PRESETS.md), sent as one `light.turn_on` with two values |
| `NUMBER` | the number | the state of a number or input_number (its slider, its -/+, a plugin's step) |
| `TEMPERATURE` | degrees | a thermostat's, water heater's or humidifier's target (its slider, its -/+, a plugin's step) |
| `RANGE` | `20\|24.5` | a thermostat's two ends, sent together (its -/+); one end that arrived before the other is on the way |
| `VOLUME` | 0-100 | a player's volume (its slider, its -/+, a plugin's step) |
| `TEXT` | the text | the state: text, input_text (their field, docs/TEXT_ENTITY.md) |
| `LOCK` | `locking`, `unlocking`, `opening` | the state ("A command to a device") |
| `ROBOT` | `starting`, `paused`, `returning`, `idle` | the state; `starting` is the screen's own word (`vacuum_live::starting`) |
| `TIMER` | `active`, `paused`, `idle` | the state, with what is left of the time |
| `TRACK` | `skip` | read as the track that plays and when it began; written as `media_skips`, which fades it |

### Adding a field

1. Add it to `optimistic::Field` in `optimistic.h`.
2. Read and write it in `wish_read` and `wish_write` in `optimistic_lvgl.h`, in the same words Home Assistant reports.
   A write that touches more than the value (the progress bar under `PLAYING`) does it there, once.
3. If a key of a tile's key row wishes it, say so in `tile_controls::wanted`; a command to a device is a row of
   `tile_controls::meant` and nothing else.
4. Add it to the table above. `tests/test_optimistic_rule.py` fails while the table and the enum differ.
5. Call `wish()` from the control.

## Where it is used, and where not yet

Through a wish today: the tap on a toggling tile, the toggle key of a wide tile, the switch and power key of a card, a
slider of anything but a cover (`commit_slider`: a brightness, a fan's speed, a volume, a number, a temperature; the fast
taps on a level's keys all count, `web/wasm/test_level_keys.mjs`), the options of a select (card rows and a tile's arrows), a thermostat's and
a humidifier's modes (card and the tile's mode bar), a water heater's modes and its away mode, a thermostat's fan and swing rows, a remote's activities, a
player's play, pause, mute, shuffle and repeat (card, tile over the whole page, key row, favourite and the tap on its ring in a console), a vacuum's chips,
every lamp of a light group's lamp page (on and off, brightness, colour, white shade), a light's colour and white shade
on its colour card (`HUE`, `KELVIN`) every row of a light's effects page
(the effect, the device's selects and numbers), a text's value sent from its field (docs/TEXT_ENTITY.md), the -/+ of a
thermostat, water heater, humidifier, number or player's volume, and the commands to a lock, a robot vacuum, a timer and a player's track. The
screensaver's player keeps the same rules in a pool of its own (`saver_wishes`): it is no tile of a page.

Not a wish, and why:

- a player's speaker and input in the library menu: the pill shows the choice at once, and a speaker is picked through
  the add-on (an event), not through an action Home Assistant answers.
- a tick on a to-do card (docs/TODO.md): an item of a list is no value of the entity, whose state is only the number of
  open items, and the item is ticked through the add-on (an event), which knows its uid. The card marks the item itself
  (`module_todo.cpp`): the tick shows at once, the item keeps its place for two seconds so the list does not move under
  the finger, the list Home Assistant sends back squares it, and a tick unanswered for ten seconds is taken back, with
  "No response" where the count stands.

Not optimistic on purpose:

- a lock's and an alarm panel's end states: "unlocked" or "armed" is never shown before Home Assistant says so. A panel,
  and a lock that asks a code, show the attempt on their keypad instead (`alarm_panel::Attempt`);
- a cover's commands: they travel (below);
- turning a player or thermostat on, a scene, script or button: nothing the screen could show
  is known before Home Assistant reports it.

A tile that runs something (a scene, a script, a button) has no wish: its tap waits for Home Assistant instead
(`Tile::waiting`, `runtime_model.h`). The wait ends when a state follows, which for these is always a new one (a scene's
and a button's state is the moment it ran, a script's `last` from the app), or `BUSY_AFTER_ANSWER` (800 ms) after
Home Assistant's "it worked" when none follows. Meanwhile further taps are swallowed, the icon breathes after a
second (`BUSY_GRACE`), ten seconds without an answer say "No response", and the 600 ms guard keeps a
bounce from running it twice. Home Assistant answers in 342 to 599 ms, so a finger that taps once a second runs it
every time (`web/wasm/test_page_frame.mjs`); only an answer that comes seconds late swallows the
next tap.

## A plugin's wish

`tessera::wish()` (plugin API 0.14, on tiles, cards and popups since 0.31) is the same wish: `wish_entity()` in the same
pool, so a lamp's own tile and a plugin's tile of it show one value. What a field's value is, which action makes it so
and where it stands in a plugin's data is `plugin_wish.h` (`tests/test_plugin_wish.cpp`).

- A plugin's tile has no fields of its own: its data is the JSON the app sent. `wish_show` writes the value into that JSON
  (`plugin_host::wish_write`: the tile's own entity, and `entities.<option>` for an entity option) and marks the tile, so
  the plugin hears it in `on_state`. The app's next message replaces the JSON, and `wish_reported` squares it as a tile's.
- The open card and popup hear it after the call that wished has returned (`wish_shown`, an LVGL async call): a plugin
  never gets an `on_state` inside its own `on_tap`. A popup hears the tile it was shown from.
- A value the data lacks (the manifest names no such attribute) is no report and shows nothing. When no tile on the screen
  knows the value the action goes out alone.
- A key that wishes takes every clean tap only where the plugin says so (`tap_repeats()` of a tile, a card and a popup, asked
  with `tap_point()` set: `allowed_wish`); by default a second tap within 600 ms is a bounce, as for any tile.
- The steps (`NUMBER`, `TEMPERATURE`, `VOLUME`) rest 700 ms, and are compared in one spelling (`plugin_wish::number`), so a
  reported 21.0 is the 21 that was wished.

## A cover on its way

A blind, a curtain or a garage door takes seconds to get where it was sent, and Home Assistant reports it on the way:
`opening` with the position from before, sometimes a position now and then, the end state when it stops. Shown as it
comes, a slider let go at 60 % jumps back to 20 % and only reaches 60 % when the cover does. So a cover's command (its
slider, its open and close keys, its slats) starts a **travel** (`components/smart_display/cover_travel.h`, tests in
`tests/test_cover_travel.cpp`) on every tile and the card of the cover:

- From the moment of the tap the tile says "Opening" or "Closing" and the cover's handle stands at the target, with a
  line at it. The cover itself stays where Home Assistant last had it and glides to each place it reports, and two
  chevrons drift the way it goes, so the cover is seen to move, and which way, also where it is out of sight
  (docs/COVERS.md, "How it moves"). The slats' own bar shows its target in its fill, faint, with a thin stripe that
  glides over it.
- Nothing is disabled and nothing covers the tile: a finger can send the cover elsewhere on its way. A press takes
  the handle where it stands, and its release starts a new travel; stop, open and close work as always. Stop ends the
  travel, and Home Assistant's next report says where the cover stood still.
- The travel ends when Home Assistant reports the cover at the target (within 2 %), reports it standing still after it
  said it was moving (stopped short: a remote, an obstacle), reports it unavailable or refuses the action. A cover
  that never says `opening` or `closing` but reports positions on its way, and the slats, which have no word for
  moving, end once their position stood still for `SETTLE` (5 s). With no sign of moving at all the travel lets go
  after `QUIET` (10 s); a cover on its way that goes silent after `SILENT` (60 s); none outlives `CAP` (3 min).

The open and close keys of a cover without positions show only the way ("Opening"), never a position.

A tap on a cover's card on a cover group's page, like a cover tile set to toggle, is Home Assistant's `cover.toggle`
itself and starts no travel: Home Assistant decides whether the cover stops, opens or closes, from what the screen
cannot know (the way a cover stopped half way went last), and the card shows the cover as Home Assistant reports it.

## Testing

- `tests/test_optimistic.cpp` runs every rule on the host: bursts, stale reports, refusals, "it worked" without a
  change, silence, slow devices, a lamp's fade as it was measured, the clock wrapping around.
- `web/wasm/test_slow_lamp.mjs` runs the same on the glass: a slider let go through a real lamp's reports, the breath, "No
  response", a refusal, a glass of ink and a lamp drawn as its own light.
- `web/wasm/test_told.mjs` does it for a step, a lock, a robot, a timer, a player's track and a to-do list.
- `web/wasm/test_console_told.mjs` does it for the console: a player with and without a volume, a lamp, a robot and a lock.
- `tests/test_tile_controls.cpp` checks what each key wishes for and which action it sends.
- On a screen, every wish logs under the tag `wish`: the value wished, what Home Assistant said, and every value put
  back. `runtime_action` logs each action sent.
- On the bench (docs/TESTING.md): a demo light, select, climate, remote and media player in the test Home Assistant,
  tapped by hand, with the screen's log open. The paths that need Home Assistant to misbehave use template switches: one
  whose action fails (a refusal), one whose action does nothing (ten seconds, then "No response") and one whose action takes a few
  seconds (a slow device).
