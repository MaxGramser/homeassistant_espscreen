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
| `ha-entity-toggle.ts` | flips the switch at once; if no new state came two seconds after the call returned, flips it back | `TAP_HOLD` |
| `hui-mode-select-card-feature-base.ts` (modes, options) | shows the chosen mode at once; puts the old one back when the call fails | a refusal reverts at once |
| `ha-state-control-lock-toggle.ts` | the same for a lock's toggle | (the lock keeps its own confirm flow, see below) |
| `ha-state-control-climate-temperature.ts` | moves the target with each press, sends the last one after a pause (debounce) | a step's quiet |
| `more-info-media_player.ts` | volume slider sends after a short pause while it is dragged | a step's quiet |
| `ha-control-slider.ts` | the slider stays where it was let go until a new state arrives | `Tile::hold_slider` |
| any of them | a new state from Home Assistant replaces what the control shows | Home Assistant decides |

Home Assistant's frontend shows play, pause, shuffle, repeat and mute only after the player reports them. The screen
goes one step further and shows them at once too, with the same rules as a toggle, because a speaker is often slow to
answer.

## The rules of a wish

A wish is one wanted value of one field of one entity (`optimistic::Field`). Its life:

1. **Shown at once.** The value is written into every tile and the open card of the entity. A card that paints itself
   (docs/CARD_PARTS.md) changes only the parts that show the value, in the same frame as the finger; another card is
   built again. Nothing greys out, no busy sheet appears, and the next tap is accepted.
2. **Out.** A choice goes out at the moment of the tap, so a fast Home Assistant is never held back. One action of a
   wish is on its way at a time: taps that come while it is (five fast taps on play) only change what is wished, and
   when Home Assistant has taken the one on its way (its answer, or its report of the value) the last wish goes out,
   and nothing when it is what was sent already. A fast Home Assistant gets nearly every tap, a slow device a whole
   burst as one action, without a timer that guesses. Where Home Assistant gives no answers the next one goes
   `NEXT_UNWATCHED` (400 ms) after the one before. A step (`quiet` in `optimistic::want`) instead goes out once the
   finger rested that long, as Home Assistant's target temperature waits a second for the last press.
3. **Sent.** The action asks Home Assistant for an answer where it can (`watch_call`). A device that takes longer
   than `SLOW_SHOW` (1 s) to come round gets "Updating..." on the tile's second line and on its card, as Apple's Home
   app says for a slow accessory; the wished value stays. A device that answers in time never shows it.
4. **Squared** by whatever comes first:
   - Home Assistant reports the wished value: the wish ends. This is the normal case.
   - Home Assistant reports the value from before the tap: that message left before the action arrived (a Hue room
     reports its lamps first and itself a second later). The wish stays in front.
   - Home Assistant reports any other value: the wish ends and that value shows. A fan that only knows three speeds
     took the nearest one; Home Assistant decides.
   - Home Assistant refuses the action: the old value comes back at once, and the tile says "Refused" for a moment.
   - Home Assistant answers "it worked" but the value does not change within `TAP_HOLD` (2 s): the old value comes back
     quietly, as Home Assistant's toggle does.
   - No answer at all: the old value comes back after `WATCHED_CAP` (9 s) when an answer was asked for, `HOLD_CAP` (3 s)
     when none could be. When Home Assistant's eight-second verdict says it never answered (the screen may not perform
     actions), the tile says so and the screen explains why once, as for any tap.
5. **A refusal ends the burst**: the value from before the first tap comes back, and what was wished after it is
   dropped.

The wish changes the value and what the screen draws from it (a switch's colour, a play key, a progress bar). The icon
Home Assistant gives a tile for a state comes with Home Assistant's next report: it depends on the integration and on
icons Home Assistant answers at runtime, so the screen never keeps a table of its own to guess it.

A control that wishes takes every clean tap (`allowed_wish`, the -/+ keys' guard): the wish folds a burst into one
action, so only a bounce of the same key within 150 ms is dropped. A control that is no wish keeps the 600 ms guard
against a second tap.

What a wish never does: guess a value the screen cannot know. The next track's title, the mode a thermostat returns
to when it is switched on, the state of a player after power on: those wait for Home Assistant, with the tile's busy
sheet (`Tile::begin`).

## Using it

In `runtime_tiles.h`, a control that changes a value calls one function:

```cpp
wish(t, optimistic::Field::OPTION, option, t.domain() + ".select_option", "option", option);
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
`key_press` (a key of a tile's key row or mode bar, through `tile_controls::wanted`) and `media_action`.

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

### The fields

| Field | Value | Read from and written to |
|---|---|---|
| `ON_OFF` | `on`, `off` | the state: lights, switches, input booleans, fans, automations, remotes, humidifiers |
| `OPTION` | the option | the state: select, input_select |
| `HVAC_MODE` | the mode | the state: climate, water_heater (also `off` from the power key) |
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
| `KELVIN` | kelvin | a white-only light or the paper card's white shade |
| `COLOUR` | `h210,80`, `k3200`, empty | a lit RGB-capable light's active HS pair or Kelvin value, one slot for both |
| `PRESET` | `80\|k2700`, `60\|h280,41`, `30\|`; `0\|` for off | a light's brightness and white shade or colour at once (its presets, docs/LIGHT_PRESETS.md), sent as one `light.turn_on` with two values |
| `NUMBER` | the number | the state of a number or input_number (a plugin's step) |
| `TEMPERATURE` | degrees | a thermostat's or water heater's target (a plugin's step) |
| `VOLUME` | 0-100 | a player's volume (a plugin's step) |
| `TEXT` | the text | the state: text, input_text (their field, docs/TEXT_ENTITY.md) |

### Advanced colour value contract (development groundwork)

The light catalogue sends HA's `color_mode` with its state. `light_colour_value::reported` interprets the active
mode, not `supported_color_modes` and not the mere presence of HS (HA can report an HS equivalent of white).
An absent mode permits the old Kelvin-first inference; an explicit mode without its required valid value, a
non-colour mode or a light that is not on yields UNKNOWN. A zero saturation is a valid HS value. The chosen
control page is independent of the reported mode. The firmware state reader records this active kind, independently of the equivalent HS colour used for the lamp accent.

`light_colour_value.h` defines a pure value for the advanced colour card: `h210,80` (one hue/saturation pair),
`k3200` (one white shade), or an empty unknown value. Changing hue must preserve saturation and vice versa,
including 0 % saturation; 360 degrees is canonicalized to 0. `action()` describes either the rendered `hs_color`
list or `color_temp_kelvin`, never both. Entering colour from an unknown or white state requires an explicit initial
pair from the caller; a value helper does not invent one. The adapter must check current entity capability,
availability and the lamp's own Kelvin bounds before sending. The value carries no UI state or pending queue.

The lit RGB-capable colour card uses `COLOUR` for both HS and Kelvin; pure CT and paper retain their existing fields.
The hue slider keeps the active saturation (including zero); entering colour from white/unknown by choosing a hue
starts at 100 %, the previous picker's behaviour. A queued colour wish carries its complete latest value and action.
An unavailable light, lost RGB capability or invalid requested Kelvin range ends that pending slot on a state report.
The paper colour keys still choose full saturation. This step does not introduce new sliders or a view selector.
The same generic state-report rules still apply: call IDs do not order HA state reports. Presets and group-member
control remain separate fields. When `PRESET` and `COLOUR` overlap on the same light, the newer colour input owns
colour. The older preset can still square or roll back its independent brightness; its unsent colour is discarded.
An older colour-only wish no longer paints or sends a queued value. A refusal of the older call rebases the
still-pending newer wish to the colour before that call. Known pre-overlap reports are kept behind the newer
wish. This does not order the physical device's actions or arbitrary later state reports; HA remains authoritative.

### Watched action replies

`watch_call` binds the ESPHome call ID to the Wish before sending the action. Its reply or timeout verdict
finds that exact SENT/LAPSED wish, not every wish of the target entity. A report that completed a wish, a new
send or a reused pool slot makes an old reply irrelevant. A watched plain action never settles a Wish,
and a Wish reply never releases an unrelated busy/slider wait. The same four watched-call slots, timeouts,
state-report rules and unwatched fallback remain; no new queue or timeout is added. Call IDs identify action
replies only, not Home Assistant state reports. Host tests exercise lookup and stale-ID rejection; runtime
and hardware validation are separate.

### Adding a field

1. Add it to `optimistic::Field` in `optimistic.h`.
2. Read and write it in `wish_read` and `wish_write` in `optimistic_lvgl.h`, in the same words Home Assistant reports.
   A write that touches more than the value (the progress bar under `PLAYING`) does it there, once.
3. If a key of a tile's key row wishes it, say so in `tile_controls::wanted`.
4. Add it to the table above. `tests/test_optimistic_rule.py` fails while the table and the enum differ.
5. Call `wish()` from the control.

## Where it is used, and where not yet

Through a wish today: the tap on a toggling tile, the toggle key of a wide tile, the switch and power key of a card, a
slider that switches an off lamp or fan on, the options of a select (card rows and a tile's arrows), a thermostat's and
a humidifier's modes (card and the tile's mode bar), a water heater's modes and its away mode, a thermostat's fan and swing rows, a remote's activities, a
player's play, pause, mute, shuffle and repeat (card, tile over the whole page, key row and favourite), a vacuum's chips,
every lamp of a light group's lamp page (on and off, brightness, colour, white shade), a light's colour and white shade
on its colour card (`COLOUR`, `HUE`, `KELVIN`; its brightness row is the tile's slider) and every row of a light's effects page
(the effect, the device's selects and numbers), and a text's value sent from its field (docs/TEXT_ENTITY.md).

Not a wish, and why:

- the -/+ of a thermostat or number: a step that already shows at once and goes out once the finger rests
  (`Tile::edit_value`, 700 ms, as Home Assistant's target temperature waits for the last press). It follows the rules of
  a step and can move onto a wish with a `quiet` when it needs to;
- the brightness, fan and volume sliders: they follow a fade towards the value let go (`Tile::hold_slider`), not one
  value, so they keep their own hold. A slider let go again while the last value is on its way goes out too
  (`commit_slider`): it says where to, so the last one holds, and the fast taps on a level's keys all count
  (`web/wasm/test_level_keys.mjs`);
- the screensaver's play key: it has no tile to write into (`saver_flipped` flips its face for five seconds);
- a player's speaker and input in the library menu: the pill shows the choice at once, and a speaker is picked through
  the add-on (an event), not through an action Home Assistant answers.
- a tick on a to-do card (docs/TODO.md): an item of a list is no value of the entity, whose state is only the number of
  open items, and the item is ticked through the add-on (an event), which knows its uid. The card marks the item itself
  (`module_todo.cpp`): the tick shows at once, the item keeps its place for two seconds so the list does not move under
  the finger, the list Home Assistant sends back squares it, and a tick unanswered for eight seconds is taken back.

Not optimistic on purpose:

- a lock's and an alarm panel's end states: "locked" or "armed" is never shown before Home Assistant says so. Their
  attempt (`alarm_panel::Attempt`) shows that a command is under way instead;
- a vacuum's and a timer's commands, which have transitional states of their own (`returning`); a later round may
  show those words at once as wishes. A cover's commands travel instead (below);
- next and previous track, turning a player or thermostat on, a scene, script or button: nothing the screen could show
  is known before Home Assistant reports it.

A tile that runs something (a scene, a script, a button) has no wish: its tap waits for Home Assistant instead
(`Tile::waiting`, `runtime_model.h`). The wait ends when a state follows, which for these is always a new one (a scene's
and a button's state is the moment it ran, a script's `last` from the app), or `BUSY_AFTER_ANSWER` (800 ms) after
Home Assistant's "it worked" when none follows. Meanwhile the tile's sheet swallows taps, and the 600 ms guard keeps a
bounce from running it twice. Home Assistant answers in 342 to 599 ms, so a finger that taps once a second runs it
every time (`web/wasm/test_page_frame.mjs`); only an answer that comes seconds late leaves the next tap under the
sheet.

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
- Nothing is disabled and no busy sheet shows: a finger can send the cover elsewhere on its way. A press takes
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
  change, silence, slow devices, the clock wrapping around.
- `tests/test_tile_controls.cpp` checks what each key wishes for and which action it sends.
- On a screen, every wish logs under the tag `wish`: the value wished, what Home Assistant said, and every value put
  back. `runtime_action` logs each action sent.
- On the bench (docs/TESTING.md): a demo light, select, climate, remote and media player in the test Home Assistant,
  tapped by hand, with the screen's log open. The paths that need Home Assistant to misbehave use template switches: one
  whose action fails (a refusal), one whose action does nothing (the two-second hold) and one whose action takes a few
  seconds (a slow device).
