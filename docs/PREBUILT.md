# Prebuilt firmware: the quick start

New screen can put firmware on a screen that GitHub built ahead, so nothing is compiled at home. It is there for every
version of the screens the project recommends: each model of the family (the Guition 10.1 as JC8012P4A1, V2 and V3) and
each part it is sold with (a SenseCAP with the GX or the DX panel). `screen_manager/app/prebuilt_variants.py` works the
list out from `boards.yaml`, for the build and for the app, so a new version there gets its firmware by itself. A board can
have other editions of it, with more plugins in it (below). A screen that needs other plugins right away, or lines of its
own (a local override), is built at home as always, and so is every update after the quick start.

## Editions: the same firmware with more plugins in it

The standard firmware has the plugins the app suggests for the board's hardware (`RULES` in
`screen_manager/app/plugin_defaults.py`): Screen camera on a board with a camera. A line in `boards.yaml` has GitHub make
another firmware beside it, with these plugins on top:

```yaml
reterminald1001:
  prebuilt: {full: [voice_assist, tap_sound]}
```

That line and `python3 tools/generate_board_shapes.py` (and `tools/generate_board_kit.py`) are all it takes: the workflow
builds it, `tools/release.py` waits for it, and New screen offers it under the quick start as a switch, in the names
of the plugins themselves, so no text goes with it. What to know when adding one:

- The name (`full`) goes into the firmware's (`reterminald1001-full`). People never see it.
- A plugin is one the plugins index offers, by its id, for every board that names it. One the index lacks, or whose needs
  the board does not meet, stops that build, so a firmware always has what it promises.
- Every edition is a build more at each push to dev and each release, for each part the board is sold with: some 11 minutes
  of a runner for an ESP32-P4, beside the others.
- Its size is in the build's log. All of it has to fit the board's update slot, with room for the next release.
- The plugins are kept with the screen as if a person had added them: the next build at home has them, and each can be
  taken off on the Plugins page. The app offers an edition only when it can keep every plugin in it.
- An app of before this, or a manifest without the edition, has the standard firmware as always.

Editions there are: `full`, with the voice assistant and the tap sound, on the Guition 10.1 (its three models), the
reTerminal D1001 and the Waveshare 10.1 (both silicon revisions), the ESP32-P4 screens with a camera, a speaker and a microphone.

## What a person sees

After the name and the way it hangs, New screen asks **How do you want to install it?** with two cards: the quick start
and building it yourself, each with what it gives and what it costs. The quick start is chosen when it can be. When it
cannot, the card stays and a line says why:

| State | Why |
| --- | --- |
| `building` | GitHub is still making it for this version. The page asks again every half minute |
| `missing` | There is none, or GitHub does not answer |
| `language` | Its fonts lack the letters of the app's language (Russian) |

Any other board, and an app without a channel (a fork, a local copy), has no prebuilt firmware, and New screen does not
ask there (`off`).
The chip's silicon revision is checked at the install, when the browser knows it. A quick start that fails can be tried
again, or built after all with **Build it instead**.

## The passport

One firmware serves every screen of a board, so everything that is one screen's own stands in one block of flash: its
passport. It holds the name, Wi-Fi, API key, OTA password, the hotspot, the language and whether it stands upright.

- 4096 bytes at `0xC000`, between ESPHome's settings and the app, which nothing else uses on a board with 8 MB of flash
  or more. A board with 4 MB has its settings there ([FLASH_LAYOUT.md](FLASH_LAYOUT.md)) and gets no prebuilt firmware.
- `TESSPAS1`, the length and a CRC-32 of the fields (both u32, little endian), then the fields: a number, a length and
  the bytes. `components/smart_display/passport.h` lists them and reads them; `screen_manager/app/passport.py` writes
  them. A field the firmware does not know is skipped.
- **The firmware only reads it.** There is no code in it that writes there, so it changes over USB and in no other way.
- The Tessera app fills it in on the person's own machine. GitHub never sees a name or a password.
- Without a passport, or with a damaged one, the screen takes random keys, joins no network, opens no hotspot, and says on
  the glass to install it again over USB. The stand-ins in the public build are therefore never in use.
- It is stored as plainly as a build at home stores the same values: who can read the flash over USB can read them.

A network chosen through the screen's hotspot wins over the passport, as it does over a build's
([wifi_keep](../components/smart_display/wifi_keep.cpp)). Installing again with another network in the passport wins
over that.

## How it is built

`.github/workflows/prebuilt.yml` runs on every push to dev that changes what a screen is made of, and for every release
before it is out: `tools/release.py ci` (or `prebuilt` alone) starts it on the release commit with the tag that commit will
get, and `publish` refuses until every board is ready at that commit. The tag itself builds only what is not there: nothing,
unless the release went out with `--without-prebuilt`. `tools/prebuilt.py` does the work:

1. A manifest says the boards are being built.
2. Every version and every edition builds by itself, in the app's own ESPHome image, with `smart_display: passport: true`,
   with its plugins at the release the plugins index offers then. Their lines in the YAML are the ones a screen's plugins
   file has (`screen_manager/app/plugin_lines.py`). It speaks every language its fonts can draw.
3. The files go on the release `prebuilt`, then the manifest that names them. A board that failed keeps the firmware it
   had on dev, and stops no other board. For a release it is built again by `tools/release.py prebuilt`, alone.

`<ref>.json` is the manifest of `dev` or of one release. An app reads only the one of the ref its own screens build from
(`core.ref()`), so a prebuilt screen runs what a build at home would have made. The last three releases stay. A new
release of a plugin reaches the quick start with the next push or release of Tessera; until then the app offers it as a
plugin update.

## In the app

- `screen_manager/app/prebuilt.py` reads the manifest, downloads the image and checks its SHA-256.
- `routes/firmware.py` answers New screen (`api/boards/<board>/prebuilt`) with the standard firmware and its `editions`, and
  takes `prebuilt` and `edition` with the profile.
- `firmware/jobs.py` (`fill_prebuilt`) takes it in place of a compile. The passport comes from the screen's own YAML,
  which New screen writes as always, so the next build is the same screen.
- The filled image is readable by the app alone and is deleted once it is on the screen.
- `ESP_SCREENS_PREBUILT` names another address for the files (to test with your own), or `off`.

## Trying it

```
python3 tools/prebuilt.py build sensecapd1 .prebuilt/out --branch dev
python3 tools/prebuilt.py build reterminald1001-full .prebuilt/out --branch dev
python3 tools/prebuilt.py manifest dev "$(git rev-parse HEAD)" .prebuilt/out/dev.json --built .prebuilt/out
```

Tests: `tests/test_passport.py`, `tests/test_prebuilt.py`, `web/tests/new-screen.spec.ts`.
