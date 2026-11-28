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
- The text is cut by the server, not by the app: the server's own message is "failed to install ... (exit 1): ..."
  followed by the end of its pip run, and the app keeps the first 300 characters of that (`_text(..., 300)`). So what
  reaches the app is pip's last line, cut at its start.
- That last line is about `argcomplete`: ESPHome 2026.11.1 asks for `argcomplete>=3.7.2` (its package metadata), the
  only requirement of it that ends in `7.2`, and pip's last line when it finds no version to install is
  `No matching distribution found for <requirement> (from esphome==2026.11.1)`.
- `argcomplete` 3.7.2 (2026-08-06) and 3.8.0 (2026-11-22) need Python 3.10 or newer; 3.7.0 and older took 3.8. So a pip
  that sees no `argcomplete>=3.7.2` runs on a Python older than 3.10, or with an index or a constraints file that holds
  it back. ESPHome 2026.11.1 itself needs Python 3.12, which pip did not object to, so the two do not fit yet: the
  server's log has to say which.
- ESPHome 2026.11.1 installs fine with pip on Python 3.13 (uv, on the same day) and in its own Docker image on Python
  3.14.

## Candidates

- The environment the server installs into runs an older Python than the server itself, or pip there is told to ignore
  a package's Python requirement.
- A constraints file in the server's environment (`PIP_CONSTRAINT`, which docs/BUILDS.md names as the way round a
  package without a ready-made build on an Intel Mac) pins `argcomplete` below 3.7.2.

## The deciding experiment

Read the server's own log of the failed provision (ESPHome Device Builder's log on the server), or run
`pip install esphome==2026.11.1` in a fresh virtual environment with the server's Python and its environment
variables. Then update the server's ESPHome: Device Builder 2026.11 brings a Python that fits.

## What the app does about it since 2026-11-28

The Build server card says **Needs an update** after such a build, with the advice to update ESPHome on the build
server and the server's own words under it, and it says ahead of a build that a server's own ESPHome is older than the
app's (docs/BUILDS.md, "When it builds here instead"). That tells the owner what to do; it does not find the cause
above.

## Pointers

`screen_manager/app/build_server.py` (`Fallback`, the `provision` reason, `last.detail`),
`web/src/components/BuildServerCard.vue`, docs/BUILDS.md "On a build server".
