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

## Measured on 2026-12-09 (dev c3cab8e3, ESPHome 2026.11.1, the CYD as users build it)

The CYD on dev builds 1,966,416 bytes, the same as 0.4.114. Each line below is a build of that commit with one
change, against that figure:

| Change | Image | Saving |
|---|---|---|
| `CONFIG_ESP_ERR_TO_NAME_LOOKUP: n` (ESP-IDF's table of error names) | 1,960,800 B | 5,616 B |
| `CONFIG_ESP_WIFI_ENABLE_WPA3_SAE: n` and `CONFIG_ESP_WIFI_ENABLE_WPA3_OWE_STA: n` | 1,903,840 B | 62,576 B |
| both, plus `CONFIG_MBEDTLS_ARIA_C: n` | 1,898,240 B (93.4 %) | 68,176 B |

ARIA adds nothing: the two options alone account for the whole saving. Without WPA3 the screen joins a WPA2 network
and a mixed WPA2/WPA3 network as before, but not a network that allows WPA3 alone.

Read from the build's map and symbols, not built as a change:

- Fonts are 241 KB. The three sizes of the 363 tile icons are 52 KB (25 px), 28 KB (16 px) and 18 KB (11 px,
  `watch_icon`); the five text fonts 15 to 34 KB each. The 160 accented letters beyond ASCII cost 68 KB over the five
  text fonts (bitmaps and 28 bytes of glyph table each).
- Every compilation unit that includes `runtime_tiles.h` carries its own guarded start-up code for the header's
  inline globals with a constructor (strings, vectors, functions, about 87 of them): 3.2 to 3.9 KB each, in seven
  units (main.cpp, page_receiver, calendar_view, energy_view, meter_view, tile_panel, media_library, and clock_tile since 2026-12-22), 25 KB in all.
  Defined once, six of those copies would go: an estimate of 21 KB, on every board.
- The calendar's unit is 65 KB and the energy card's 39 KB; neither is a module.
- The self test's layout check (`check_tile_geometry`, `screen_diagnostics`) is about 6 KB.

## Candidates

- The settings page drawn from fewer parts on a board that is not `ui::large()`: the CYD has no list beside the page.
- Fonts: a step of the fixed set the CYD does not use on any of its cards (every font costs flash).
- A part only the larger boards get becoming a module (docs/MODULES.md), as the energy history is.

## Solved on dev (2026-12-09)

Three of the candidates above went in, on branch lite-flash, measured on the CYD with ESPHome 2026.11.1 (the first two
steps on c3cab8e3, the last two on dev 04f51ee1, which added a few icons):

| Step | Image | Share of the slot |
|---|---|---|
| dev before (c3cab8e3, the same as 0.4.114) | 1,966,416 B | 96.8 % |
| without WPA3 on a lite screen (`modules.LITE_SDKCONFIG`) | 1,903,840 B | 93.7 % |
| and the headers' globals defined once (`sd_global.h`) | 1,880,672 B | 92.6 % |
| and the calendar's grids and the energy card's flow as modules of the full tier | 1,832,016 B | 90.2 % |

The table of ESP-IDF's error names stays (5.6 KB): it names the errors in a report. The Hosyond and the CYD with the
ILI9342 were not built again; they share the code and look and should move by about the same. The release states the
figures of all three. This file stays a release long after that.

On 2026-12-16 (dev 1592981b, ESPHome 2026.11.1) all three were built before the release: the CYD 1,871,280 B (92.1 %),
the CYD with the ILI9342 1,871,312 B (92.1 %), the Hosyond 4.0 1,884,000 B (92.7 %), each under the 93 % where a release
ships fixes only. What dev added since 04f51ee1 (not measured per change) took 39 KB of
the 47 KB saved above.

## The calendar and the energy card whole again (2026-12-25)

The two modules of 2026-12-09 are gone: every board draws the calendar's columns, week and month and the energy card's
flow. Measured on dev 10f98d0ec with ESPHome 2026.11.1, before and after:

| Board | Before | With both cards whole |
|---|---|---|
| CYD, and the CYD with the ILI9342 | 1,850,768 B (91.1 %) | 1,896,688 B (93.4 %) |
| Hosyond 4.0 | 1,863,744 B (91.7 %) | 1,909,744 B (94.0 %) |

That is 46 KB, over the 93 % from which a release ships fixes only; the maintainer said yes (2026-12-25). A next feature
on these boards comes with a saving of its own size. Seen while looking for one: libsodium's table for the base point of
its curve is 12 KB (`ed25519_ref10.c`, the API's encryption), and LVGL's default theme is what brings its scale, roller
and spinner in. Neither was tried.

## The deciding experiment

`tools/check.sh --firmware --board cyd` with `--baseline 1948784` (and `--board hosyond40` with
`--baseline 1961440`) before and after each candidate: what each saves, so the next feature on the 4 MB boards comes with a saving of at least its own size.

## Pointers

`tools/check.sh` (the flash budget), `tools/profiles.py` (`flash_mb`), `components/smart_display/settings_screen.h`,
`components/smart_display/modules.py`, docs/RELEASING.md "Flash budget of the CYD and every 4 MB board".
