# A Waveshare 4 inch does not come back from its night standby

Open since 2026-12-28 (TR-W153F2, firmware 0.82.0, app 0.4.134, plugins voice_assist 0.6.0 and waveshare4b_audio 0.1.2).

## The symptom

The owner: it does not wake from its automatic standby at night any more. The screen was off the network when the report
was made, so there is no live log. Whether the glass was dark, or lit and deaf to a finger, the report does not say.

## What we know

- **The last crash the app saw is of 2026-12-26 11:48 UTC**, two days before (the memory inside the chip,
  [s3-network-memory.md](s3-network-memory.md)). None is recorded after it. A crash that is followed by a start reaches
  the app; one that never gets back on the network does not.
- Home Assistant's log holds 115 connection errors to 2026-12-28 09:04 UTC: no route to the host, timeouts, once a
  handshake that ran out after 60 s. The last `screen_message` that timed out is of 04:53 UTC.
- A second screen in that house, an EchoEar, timed out on `screen_message` too, and in the app's log both stop answering
  pings around the same point. That log has no times.

## Candidates

1. The network of the house: two screens gone together point there. It does not explain a glass that stays dark at a tap,
   which needs no network.
2. The firmware hangs, in or after the standby, without a crash to record.
3. The memory inside the chip: Wi-Fi that finds none cannot come back. This screen rests at about 22.7 KB and fell to
   under 2 KB two days earlier. Nothing in the report shows its memory in that night.

## The deciding question, and the experiment

Ask the owner: does a tap light the glass, does the screen answer a ping, does it come back by itself, and did the
router do anything that night? A glass that lights rules out candidate 2. Then a night on a Waveshare 4 inch with both
plugins, the free memory inside the chip logged every minute, and the access point switched off and on once.
