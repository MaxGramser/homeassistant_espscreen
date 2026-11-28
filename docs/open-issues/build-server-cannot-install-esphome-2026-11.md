# A build server on ESPHome 2026.10 cannot install the app's ESPHome 2026.11.1

## The symptom

Since the app builds with ESPHome 2026.11.1 (dev bf5d25cb, 2026-11-28), a build server running ESPHome Device Builder
2026.10.1 refuses every build the app sends: the app's log says
`<screen>.yaml builds here: the build server provision (failed to install esphome==2026.11.1 for a remote build (exit 1): ...7.2 (from esphome==2026.11.1)`,
and the build runs on the app's own machine instead (`Fallback('provision')`, screen_manager/app/build_server.py). The
builds succeed there, but on a Home Assistant host they take 20 to 40 minutes where the server took a few, and a
board with an ESP32-P4 close to an hour.

## What we know

- 2026-11-28, a home Home Assistant with a build server on a Mac: three screens (a CYD, a Guition 4 inch, a reTerminal
  D1001) were rebuilt on the app's ESPHome 2026.11.1, each through the fallback; all three run and report
  `0.68.0 (ESPHome 2026.11.1)`.
- The server installs the app's version (`target_esphome_version`) beside its own with pip. That pip run exits 1.
- Until 2026-11-28 the app kept the first 300 characters of what the server said. The server's message is its own
  sentence ("failed to install esphome==2026.11.1 for a remote build (exit 1):") followed by the end of its pip run,
  which is pages of what pip collected with the reason in its last lines. So the reason was cut off, and what was left
  read as if pip had stopped at `argcomplete`: `...7.2 (from esphome==2026.11.1)`, then
  `Using cached argcomplete-3.8.0-py3-none-any.whl.metadata`. Pip found that package; the first reading here, that it
  could not, was wrong.
- The app now keeps both ends of the message (`_said` in build_server.py) and the Build server card shows it. The
  next build that falls back on that server says what pip ended on.
- ESPHome 2026.11.1 installs fine with pip on Python 3.13 (uv, on the same day) and in its own Docker image on Python
  3.14.

## Candidates

Open until the last lines of that pip run are read:

- A package ESPHome 2026.11.1 pins has no ready-made build for the server's computer and does not build there (the way
  `cbor2` did not on an Intel Mac with ESPHome 2026.9, docs/BUILDS.md).
- The environment the server installs into runs a Python that one of the pinned packages does not take.
- A constraints file in the server's environment (`PIP_CONSTRAINT`) pins a package to a version ESPHome 2026.11.1 no
  longer accepts.

## The deciding experiment

Read the Build server card after the next build that falls back (it shows the last lines of the server's pip run), or
the server's own log of the failed provision, or run `pip install esphome==2026.11.1` in a fresh virtual environment
with the server's Python and its environment variables. Updating the server's ESPHome is the first thing to try. A
server on the very version the app builds with installs nothing beside its own, so it builds whatever the cause was;
on any other version it still has to install the app's, and may fail the same way until the cause is known.

## What the app does about it since 2026-11-28

The Build server card says **Needs an update** after such a build, with the advice to update ESPHome on the build
server and the server's own words under it, and it says ahead of a build that a server's own ESPHome is older than the
app's (docs/BUILDS.md, "When it builds here instead"). That tells the owner what to do; it does not find the cause
above.

## Pointers

`screen_manager/app/build_server.py` (`Fallback`, the `provision` reason, `last.detail`),
`web/src/components/BuildServerCard.vue`, docs/BUILDS.md "On a build server".
