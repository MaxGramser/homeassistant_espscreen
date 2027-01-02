# The lock

One code of four digits per screen, set in Tessera. It closes the whole screen whenever that comes to rest, as a
computer's does after its screensaver, or single pages, or both. The lock is about operating: a locked screen still
shows its page, and a page with a lock shows only its name. Nothing in the house can be changed from either without the
code.

## Using it

Open a screen in Tessera, **Settings**, **Lock**, and choose a code. Then choose what it locks; a code alone locks
nothing.

- **The whole screen.** It locks with every standby, after every restart, and when no finger touched it for the time of
  *Standby after*, also when something in the room keeps it lit or Auto standby is off. The page stays in sight with a
  small lock beside the clock. The first tap brings the keypad, and 30 seconds without a finger take it away again.
- **A page.** Turn on the lock in the page's own settings, in its ··· menu or on the Lock part. Whoever opens the page
  gets the keypad instead of its tiles, on a large screen as a card that cannot be tapped away. The bar and the Dock work
  on, so there is always a way out. The page locks again as soon as it is left, and with every rest as above. If nobody
  gives the code for a minute, the screen goes back to its Home page.

With both on, the code of the screen also opens the page that stands there. There is one code, one keypad and one count
of wrong codes per screen.

**A forgotten code** is replaced in Tessera: choose a new one, or remove the code, which takes every lock off. A new code
also ends a wait. The screen itself has no way to change, show or reset it. Installing the firmware again, over Wi-Fi or
over USB, keeps the code and the lock; only erasing the whole screen over USB takes them away, with everything else it
keeps.

### Wrong codes

Three mistakes cost nothing. Then every wrong code makes the keypad wait, longer each time:

| Wrong codes in a row | The wait |
|---|---|
| 1 to 3 | none |
| 4, 5 | 1 minute |
| 6, 7 | 3 minutes |
| 8, 9 | 5 minutes |
| 10 to 12 | 10 minutes |
| 13 to 15 | 20 minutes |
| 16 to 19 | 45 minutes |
| 20 to 24 | 1.5 hours |
| 25 to 29 | 3 hours |
| 30 and more | 6 hours |

The count survives a restart, and a wait that was running starts again in full, so pulling the plug wins nothing. The
right code ends the count.

### What comes over a locked screen

A doorbell, a call, an alert and the alarm always come, and the lock is there again behind them.

| Without the code | The code first |
|---|---|
| Answer, decline and hang up; the sound and the microphone; close a ring | Open the door |
| An alert's OK | A choice of an alert, and a key with words of its own, since an automation may act on it |
| The alarm's keypad, which asks the alarm's own code | Arming or disarming an alarm that asks no code |
| | The camera behind an alert |

What an automation opens otherwise (a page, a camera, a plugin's popup) waits behind the lock. An automation may still
choose the page, which then shows with its lock; a page with a lock asks its code however it was opened: a link, a
swipe, the Dock, an automation or a new layout.

### What it does not do

It keeps children, guests and passers-by from operating the house. It is no safe. Someone with a USB cable, time and the
knowledge can read the screen's memory, and four digits are found quickly from there; someone who can open Tessera can
set a new code. A lock also hides nothing that the page without one shows.

## Where things are

| File | What it holds |
|---|---|
| `components/smart_display/glass_lock.h` | the rules: what is locked now, what a digit does, the waits, what a restart remembers. Free of LVGL and ESPHome |
| `components/smart_display/code_lockout.h` | the count and the wait, shared with the alarm's keypad, which brings its own table |
| `components/smart_display/code_pad_lvgl.h` | the keypad, one for the alarm, a lock tile and this lock |
| `components/smart_display/lock_layout.h` | where the keypad stands on every glass |
| `components/smart_display/lock_view.cpp` | the drawing and the wiring, a compilation unit of its own |
| `screen_manager/app/screen_lock.py` | what the app keeps, and the hash |
| `screen_manager/app/manager/locks.py` | the code and the choice on their way to the screen |
| `web/src/stores/lock.ts`, `LockCard.vue` | the editor |
| `web/src/model/locked-pages.ts`, `web/wasm/settings_transport.h` (`locked_pages`) | the small lock in the Dock the editor draws: its firmware locks nothing and only marks the pages it is told |

### The code is nowhere

The app makes a salt and a slow hash of the code (1000 rounds of SHA-256) and hands both to the screen with the action
`set_lock_code`, over its own encrypted connection. It never goes through Home Assistant, whose history and logbook
keep an action's data. The app then forgets the code: `screen-locks.json` says only that there is one, and what locks.
The screen keeps salt, hash, count and wait in its own preferences. There is no entity of it, no MCP tool, and no line in
a log, a report or the screen's state beyond "a code is set". While a code is being typed, the log does not say where the
finger lands.

### What locks

What locks is not part of the layout. It is a message of its own (`{"op": "lock", "on": 1, "pages": ["…"]}`, by
[page id](PAGES.md#a-pages-id)), which the app sends at the start of every session and before a layout, so a page is
never on the glass before its lock. A layout that is undone, restored from a backup or copied to another screen
therefore never opens or closes anything. The screen checks every code itself and keeps whether the whole screen locks, so
it locks and opens without Home Assistant and without the app. The pages it knows for as long as it runs: after a
restart they come with the session, before the layout, which a screen does not keep either.

A screen says in its hello that it has the lock (`"lock"` among its features). Older firmware does not, and the editor
then says that the screen needs an update first.

### On the glass

The locked screen is a view of `glass_owner.h` (ARCHITECTURE, "Who has the glass"), right under the alerts. An unseen sheet
over the page takes every finger, and keys of the board and edge swipes ask the same `lock_view`. A view above it that is
about to change something in the house calls `lock_view::code_first()`: true means that the keypad is there now and the
tap does nothing. **A new key that changes something and can stand above the lock has to ask it.**

The tiles of a page with a lock are not made until the code is given: `tile_closed()` stops them, and with them the
pictures, streams and history they would fetch. Such a page is never built ahead or kept (docs/KEPT_PAGES.md).

The count is written to flash with each wrong code, before the keypad says so, and when the count ends. The waits keep
that rare.

## Tests

- `tests/test_glass_lock.cpp`: the rules, with a clock the test moves. `tests/test_screen_standby.cpp`, `the_lock_closes`:
  when a screen locks. `tests/test_glass_owner.cpp`, `a_locked_screen`: what comes over it.
- `web/wasm/test_lock.mjs`: a finger that tries to get past it, on the firmware's own drawing.
- `tests/test_screen_lock.py`: the app, and that its hash is the screen's. `web/tests/lock.spec.ts`: the editor.
