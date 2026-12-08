# The CYD's flash at 96.8 % of its update slot

## The symptom

The CYD (ESP32, 4 MB of flash) builds an image of 1,966,416 bytes at release 0.4.114 (firmware 0.73.0, ESPHome
2026.11.1): 96.8 % of its update slot of 2,031,616 bytes, 65,200 bytes free. Over 97 % a release may not go out
(docs/RELEASING.md, "Flash budget of the CYD and every 4 MB board"), which leaves some 4.5 KB.

## What we know

- 0.4.113 (firmware 0.72.0) built 1,948,784 bytes on the same ESPHome (95.9 %): this release grew the CYD by 17,632
  bytes, most of it the screen's settings in the app's look (settings_screen.h, its parts, rows and groups) and the
  thermostat card's new setpoint and option list (climate_card_lvgl.h, select_card_lvgl.h). 1,552 bytes of it are the
  settings page's drawing in a compilation unit of its own (settings_screen.cpp), which the 4-inch Guition's literal
  margin asked for (7.3 KB, under the floor of 8 KB; 13.9 KB after).
- The rules say a release between 93 and 97 % ships fixes only, and a growth of more than 8 KB needs a matching saving
  or the maintainer's explicit yes. The maintainer said yes for 0.4.114 (2026-12-08): it goes out as it is.
- The ILI9342 CYD (`cyd9342`) and the Hosyond 4.0 inch (`hosyond40`) share its chip, code and look and sit within a few
  KB of it; they build on main after the release (CI), where a board over the line fails.

## Ruled out

Nothing yet: no saving was looked for before this release.

## Candidates

- The settings page drawn from fewer parts on a board that is not `ui::large()`: the CYD has no list beside the page.
- Fonts: a step of the fixed set the CYD does not use on any of its cards (every font costs flash).
- A part only the larger boards get becoming a module (docs/MODULES.md), as the energy history is.

## The deciding experiment

`tools/check.sh --firmware --board cyd` with `--baseline 1948784` before and after each candidate: what each saves, so
the next feature on the CYD comes with a saving of at least its own size.

## Pointers

`tools/check.sh` (the flash budget), `tools/profiles.py` (`flash_mb`), `components/smart_display/settings_screen.h`,
`components/smart_display/modules.py`, docs/RELEASING.md "Flash budget of the CYD and every 4 MB board".
