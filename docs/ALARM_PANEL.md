# The alarm panel

An `alarm_control_panel` entity is a tile with Home Assistant's card and code dialog: a shield in the state's colour, a
key per mode the panel supports, and a keypad when a mode asks for a code. A lock with a code uses the same keypad.
`components/smart_display/alarm_panel.h` holds the logic and the layouts (tested by `tests/test_alarm_panel.cpp`),
`alarm_panel_lvgl.h` draws them, and `tests/test_alarm_panel.py` keeps the firmware, the app and the editor in step.

## What Home Assistant says, and what it does not

A panel reports `code_format` (`number`, `text` or nothing) and `code_arm_required`. It never reports how long a code
is: the manual alarm takes a code of any length or a template, template and MQTT panels say only `number`, and Alarmo
keeps a code per person. Home Assistant's own card and dialog never send a code by themselves. The screen follows that:
it guesses no length.

A panel reports these for the state it is in. Alarmo has no `code_format` while it is disarmed and arming needs no
code, and one as soon as it arms. So the screen decides at each tap from what the panel says at that moment, and the
Alarm tab says "asks no code" only of a panel that is on and has none (`alarm_screens.asks_code`).

A panel that takes the action and changes nothing says nothing to Home Assistant either. Alarmo is one, for a wrong
code and for a door that stands open, but it fires the event `alarmo_failed_to_arm` with the reason, for disarming too.
The app passes that on with the panel's message for 15 seconds (`af`: an id, `code` or `open`, and the names of what
is open; `alarm_screens.refusal`), and the screen settles its attempt with it (`alarm_told`): a wrong code is told at
once instead of after `ATTEMPT_WAIT_MS` (10 seconds, which is a third of an entry delay of 30), and a panel that will
not arm because something is open never counts as a wrong code. Its card says what is open for six seconds.

A screen short of memory lets go of what only some tiles carry (docs/TILE_MEMORY.md), but never of whether an alarm or
a lock asks for a code (`Tile::coded`): without it the keypad would stay away and the action would go out bare.

A code goes out as the action's `code` and is wiped on the screen at once; it is never logged or stored. Three wrong
codes lock the keypad for 30 seconds, and every wrong code after that doubles the time, up to 15 minutes.

## The keypad

The keypad takes the card's place right under its bar, whose name says what the code is for (Disarm, Arm away). The
dots and one line of words stand above the keys, or beside them on glass at least 1.3 times as wide as it is tall.

- **The keys are as large as the room allows.** The twelve keys share all the room the dots leave, a finger's size at
  the least. A key is never more than 2.1 times as wide as it is tall, or more than 1.4 times as tall as it is wide.
- **Up to a large phone keypad's size.** A key stops growing at 24 mm wide and 18 mm tall (`KEY_W_MAX_MM`,
  `KEY_H_MAX_MM`), so a 7 or 10 inch screen shows a keypad of a hand's size in its middle instead of keys of a hand's
  width each. On the CYD and the 4 inch boards the room runs out first.
- **One keypad.** Its drawing is `code_pad_lvgl.h`, shared with a lock's tile and the screen's own lock
  ([LOCK.md](LOCK.md)). Each brings its own code and its own waits.
- **The keys beside 0.** Delete on the left takes back the last digit, and OK on the right sends the code. When the code
  sends itself, the left one is empty and Delete moves to the right, where a phone has it.

Measured by `tests/test_alarm_panel.cpp` with the card's bar at the top, a key is about 10 × 6 mm on a CYD lying down,
19 × 9 mm on the Guition 4 inch, and 24 × 18 mm on the 7 and 10 inch screens, where the ceiling holds it.

## When the alarm goes off

While the panel is `pending` (someone came in and the entry delay counts) or `triggered`, and disarming asks for a code
the screen can type, the card is the keypad at once, on red over the whole glass. The line under the dots says what is
going on and how long is left ("Pending · 0:24"). Back closes the card, since there is no card behind it, and a tap on
the tile opens the keypad again. Closed while it counted, it comes back by itself as the alarm goes off; one that stands
then stays as it is, with the digits that were typed. The screen wakes with this keypad when the state arrives (`alarm_state_arrived`).
During the exit delay (`arming`) the card keeps its one Disarm key, as Home Assistant's dialog does.

No automation is needed for this: every screen follows the alarm's state itself.

**It comes at once.** An alarm's state has a lane of its own from Home Assistant to the screens (`Manager.alarm_now`,
`page_delivery.Sender.hurry`). The sync loop gathers what changes for a quarter of a second, and a round may wait for a
forecast or a calendar; an alarm waits for neither, and a round that is sending slips it in between two messages. A value
is made at the moment it goes, so a round that worked out "armed" a moment ago never takes "pending" back. And every
screen has a round of its own (`Manager.start_pass`), so one that does not answer holds up nobody else: in one line
behind a screen that had just gone, the keypad came after four seconds and more (2026-12-13).
What makes that value is kept until the screen's next round (`page_values`), so it holds the manager and never the round
(`page_service.Round.deliver`): while it held the round, each round kept the one before it, and the app grew by tens of
megabytes an hour (GitHub #619, `tests/test_page_api.py`).
`tests/test_screen_passes.py` holds all of it.

**Nothing lies over this card** (firmware 0.78.0+). It claims the glass as the highest of everything that fills it by
itself (`alarm_claim`; docs/ARCHITECTURE.md, "Who has the glass"): an alert, a doorbell's ring, a call and a plugin's
popup that stood there wait, and so does what comes while the code is typed. They are there again when the panel is
disarmed or the card is closed. The card holds the screen lit and its place until then: the standby time, Back to page 1
and a page Home Assistant opens leave it alone. An alarm that asks for no code gets the same place for its Disarm key.

## The Alarm tab of Events

The editor's **Events** page has an **Alarm** tab with every alarm panel Home Assistant has, and three choices for each.
They belong to the alarm, not to a tile: one alarm has the same codes on every screen. The app keeps them
(`screen_manager/app/alarm_screens.py`, served at `api/alarms`) and gives them to every tile of that alarm on every
screen.

- **Screens that open the keypad.** Every screen by default, a screen added later too; turn **Every screen** off to
  choose them. A chosen screen that has the alarm on no page gets it as a tile without a cell, the way an entity of the
  top bar comes (`bar` in the tile's message), so its card can open there. It costs a tile in the screen's memory, and
  the app and the editor count it (`core.layout_cost`, `alarmEntities` in `web/src/model/memory.ts`). A screen that is
  not chosen gets `alarm_wake: "off"` on the alarm's tiles and stays quiet; its tile still opens the card with a tap.
  A screen whose firmware takes no tiles without a cell (before firmware 0.56.0) wakes only for an alarm on its pages.
- **Send the code after.** The OK key by default, or 4 to 8 digits (`send_after`, `catalogue/alarm_control_panel.yaml`).
  The last digit then sends the code, without OK, and the keypad shows exactly that many dots. Only the person knows
  the length, and a code sent too early counts as a wrong one, so the tab says to choose it only when every code of
  that alarm has that many digits. A lock's keypad has no such choice and keeps its OK key.

- **After the right code.** Where the screen goes on which the code was typed (`after`, sent as `alarm_after`): back to the
  page it was on (the default), a page, its screensaver, or the alarm's card stays. Which page is chosen per screen
  (`pages`) and kept by the page's id, so it stays that page however the pages are ordered. The screen gets the place the
  page has in the layout the option travels with, as for a Go to page tile: one byte on a tile, and never another page.
  A screen without a choice, or whose page is gone, takes its home page. See the next section.

An older screen ignores these options. A change gives every screen its tiles again (the alarm's choices are part of the
layout's fingerprint, `page_delivery.configuration`). They never go as the short edit of names and colours, which carries no
options: everything in that fingerprint but those names and colours sends the layout (`appearance_configuration`). An alarm that keeps the defaults is not stored.

## Once the alarm is off

Whoever comes home and types the code wants the lights, not the keys to arm the alarm again. So the keypad that came by
itself goes by itself too (`alarm_panel::Visit`, `alarm_go_on`):

- **The screen the code was typed on** says for a moment that the alarm is off (`OFF_SHOWN_MS`, 1.5 seconds; a glass of
  ink skips it) and then does what the Alarm tab says. A finger that comes down in that moment keeps the card. The same
  holds for a code typed on a card someone opened from the tile, and for the Disarm key of a panel that asks no code,
  where its card came by itself. Arming with a code leaves the card as it is.
- **Typed here** means that this screen sent the code and then saw the alarm go off within the time an attempt lives
  (`ATTEMPT_WAIT_MS`). A refused code ends the attempt, so an alarm that somebody else turns off makes no screen this one.
  One case cannot be told apart: a panel that never says it refused a code, turned off elsewhere within that time. The
  screen with the wrong code then counts as the one it was typed on.
- **Every other screen the alarm woke** goes back at once to what it did, whatever the choice: the card closes on the page
  it covered, and a screen that was in standby and that nobody touched rests again, one by hand again by hand
  (`Standby::rest_again`). A card or the settings page that stood open when the alarm came does not come back.
- A panel that arms itself again after it went off gives the screens back in the same way.
- **A card someone opened by hand stays** on a screen where no code was typed, also when that screen had been woken, was
  closed and then opened again.
- **No lock opens by it** ([LOCK.md](LOCK.md)). A screen that was locked when the alarm came stands behind its lock again,
  and a page with a lock asks for its code as after any turn to it. The alarm's code is not the screen's.
- **What is in the way waits.** While a finger is on the glass, or another alarm this screen wakes for still counts or goes
  off, nothing moves. A screen on which an alert, a ring or a call waited behind the alarm stays lit for it. And whoever
  closed the card, or taps another mode in that moment, keeps the screen as it is.

## Where a change goes

- the logic and the layouts: `alarm_panel.h`, with `tests/test_alarm_panel.cpp`;
- the drawing: `render_code_pad`, `render_alarm_detail` and what its keys do (`alarm_digit_tap`, `alarm_ok_tap`, `alarm_mode_tap`) in `alarm_panel_lvgl.h` (back on the keypad in `detail_lvgl.h`);
- the choices per alarm: `alarm_screens.py` (with `alarm_tiles` in `page_service.py`), the lengths in
  `catalogue/alarm_control_panel.yaml`, the tab `web/src/components/AlarmView.vue` and its words under `editor.alarm` in
  `screen_manager/translations/en.json`; on the screen `send_after`, `alarm_quiet` and `alarm_after` in `receive_options.h`;
- the card read from the real firmware: `web/wasm/test_alarm_card.mjs`;
- the walk through the card on every board: the alarm round of `tools/render/run.py`.
