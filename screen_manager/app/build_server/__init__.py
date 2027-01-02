"""Builds on a build server (docs/BUILDS.md, "On a build server"): ESPHome Device Builder's remote build, with this app
as the side that sends.

A Raspberry Pi takes a long time over a screen's firmware and sometimes runs out of memory. Many people already run a
build server on a faster computer, or on more than one: ESPHome Desktop, ESPHome Device Builder, or `esphome-device-builder
--remote-build-only`. This app pairs with one the way a Device Builder pairs with it (its "peer link") and sends it
the screen's YAML to compile; the firmware comes back, and everything after the build stays here as before: OTA, USB,
the browser download, the bridge and the wide partition table (Firmware.run with `esphome upload --file`).

The build server stays ESPHome's. This module only speaks the sending side of its peer link, as Device Builder's own
offloader does (github.com/esphome/device-builder, docs/ARCHITECTURE.md "Remote build"):

- A WebSocket to ws://<host>:<port>/remote-build/peer-link (6055 by default). Every frame is one binary message:
  three Noise_XX_25519_ChaChaPoly_SHA256 handshake messages (msg1 carries `{"intent": ...}` in the clear, msg3 our
  details encrypted), then the receiver's `intent_response`, then JSON application frames, each encrypted.
- Pairing: `preview` shows the server's key (its fingerprint, seven emoji), `pair_request` asks to be let in (with the
  one-time key a headless server prints), `pair_status` waits for the person to accept it on the server.
- Building: one long-lived `peer_link` session with pings, on which `submit_job` (the bundle `esphome bundle` makes, in
  chunks) goes out, `job_state_changed` and `job_output` come back, and `download_artifacts` fetches the build.

More than one can be paired (servers.py), each with a link and a build of its own, so as many screens compile at once as
there are free servers; choice.py says which server takes a build: the first that can, in the person's order.

Whatever goes wrong before a server builds, or whenever its link drops, the build goes to the next server, and runs here
when none is left (`Fallback`, Firmware.compile); the log and the page say why. With this machine switched off it waits
for a server instead. Only a compile that failed on the server is a failed build (`Failed`): the same YAML fails here
too, after a much longer wait. The server builds with the ESPHome this app has (`target_esphome_version`): it installs
that version once, beside its own.

The protocol has no version number of its own (asked upstream: github.com/orgs/esphome/discussions/3910). Fields come
and go additively; a frame this module does not know is ignored, and one it cannot read ends the session, which again
means a build here."""
from build_server.bundle import bundle_folder_plugins, follows_branch, REUSE_MOVING_SECONDS, stage_artifacts
from build_server.identity import esphome_version, fingerprint, pin_of
from build_server.link import Link, PATTERN
from build_server.server import BuildServer
from build_server.servers import BuildServers
from build_server.words import Failed, Fallback, FALLBACK_NOTES, NOT_HERE, OWN_TROUBLE, PATH, Refused, said, SAID_MAX

__all__ = ('BuildServer', 'BuildServers', 'bundle_folder_plugins', 'esphome_version', 'Failed', 'Fallback', 'FALLBACK_NOTES',
           'fingerprint', 'follows_branch', 'Link', 'NOT_HERE', 'OWN_TROUBLE', 'PATH', 'PATTERN', 'pin_of', 'Refused',
           'REUSE_MOVING_SECONDS', 'said', 'SAID_MAX', 'stage_artifacts')
