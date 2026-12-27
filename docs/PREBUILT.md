# Prebuilt firmware: the quick start

New screen can put firmware on a screen that GitHub built ahead, so nothing is compiled at home. It is there for every
version of the screens the project recommends: each model of the family (the Guition 10.1 as JC8012P4A1, V2 and V3) and
each part it is sold with (a SenseCAP with the GX or the DX panel). `screen_manager/app/prebuilt_variants.py` works the
list out from `boards.yaml`, for the build and for the app, so a new version there gets its firmware by itself. A screen that needs plugins right away, or lines of its own (a local override), is built
at home as always, and so is every update after the quick start.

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
2. Every version builds by itself, in the app's own ESPHome image, with `smart_display: passport: true`. A board with a
   camera gets the plugin Screen camera, at the release the plugins index offers then. It speaks every language its
   fonts can draw.
3. The files go on the release `prebuilt`, then the manifest that names them. A board that failed keeps the firmware it
   had on dev, and stops no other board. For a release it is built again by `tools/release.py prebuilt`, alone.

`<ref>.json` is the manifest of `dev` or of one release. An app reads only the one of the ref its own screens build from
(`core.ref()`), so a prebuilt screen runs what a build at home would have made. The last three releases stay. A new
Screen camera reaches the quick start with the next push or release; until then the app offers it as a plugin update.

## In the app

- `screen_manager/app/prebuilt.py` reads the manifest, downloads the image and checks its SHA-256.
- `firmware/jobs.py` (`fill_prebuilt`) takes it in place of a compile. The passport comes from the screen's own YAML,
  which New screen writes as always, so the next build is the same screen.
- The filled image is readable by the app alone and is deleted once it is on the screen.
- `ESP_SCREENS_PREBUILT` names another address for the files (to test with your own), or `off`.

## Trying it

```
python3 tools/prebuilt.py build sensecapd1 .prebuilt/out --branch dev
python3 tools/prebuilt.py manifest dev "$(git rev-parse HEAD)" .prebuilt/out/dev.json --built .prebuilt/out
```

Tests: `tests/test_passport.py`, `tests/test_prebuilt.py`, `web/tests/new-screen.spec.ts`.
