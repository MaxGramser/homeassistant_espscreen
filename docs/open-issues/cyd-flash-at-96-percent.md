# The CYD's flash at 96.8 % of its update slot, the Hosyond's at 97.4 %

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
- The ILI9342 CYD (`cyd9342`) shares its chip, code and look and builds 1,966,416 bytes (96.8 %) on main after the
  release.
- The Hosyond 4.0 inch (`hosyond40`) shares them as well, and the same features, but was already 12.7 KB larger
  (not measured why yet): 1,961,440 bytes (96.5 %) at 0.4.113, 1,979,136 bytes at 0.4.114, which is 97.4 % of the
  same slot (52,480 bytes free). The build on main after the release fails its flash budget for that; the image still
  fits its slot. The maintainer said yes to leave it as it is (2026-12-08). To come under 97 % again it needs a saving
  of at least 8,469 bytes, so the next feature that reaches the 4 MB boards brings a saving of its own size plus that.
- Lesson for the next release: the sample builds only the CYD of the three 4 MB boards, and with the CYD over 90 %
  `tools/check.sh` warns to build the other two before the release (`tools/check.sh --firmware --board cyd9342 --board hosyond40`, some ten minutes).
  That was not done for 0.4.114; the Hosyond's 96.5 % at 0.4.113 plus the CYD's growth already said it would cross.

## Ruled out

Nothing yet: no saving was looked for before this release.

## Candidates

- The settings page drawn from fewer parts on a board that is not `ui::large()`: the CYD has no list beside the page.
- Fonts: a step of the fixed set the CYD does not use on any of its cards (every font costs flash).
- A part only the larger boards get becoming a module (docs/MODULES.md), as the energy history is.

## The deciding experiment

`tools/check.sh --firmware --board cyd` with `--baseline 1948784` (and `--board hosyond40` with
`--baseline 1961440`) before and after each candidate: what each saves, so the next feature on the 4 MB boards comes with a saving of at least its own size.

## Pointers

`tools/check.sh` (the flash budget), `tools/profiles.py` (`flash_mb`), `components/smart_display/settings_screen.h`,
`components/smart_display/modules.py`, docs/RELEASING.md "Flash budget of the CYD and every 4 MB board".
