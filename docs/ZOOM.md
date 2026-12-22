# A Zoom meeting on a screen

An experiment, off for everyone: a screen joins a Zoom meeting that its owner planned, from the Call tile's list, with its
own camera and microphone. It works for meetings of one Zoom account alone, the one that made the Zoom app below.

## The parts

- **The engine** (`bridges/zoom/engine.cpp`): one meeting, with Zoom's Meeting SDK for Linux. It starts the meeting as its host,
  hands on the picture of who speaks and the mix of the voices, and sends the screen's camera and voice. It stores nothing.
- **The bridge** (`bridges/zoom/bridge.py`): reads the account's upcoming meetings, runs the engine while a screen is in one, and
  holds a websocket to the app. It listens on no port.
- **The app** (`screen_manager/app/zoom_calls.py`): a meeting is an end of a call as a screen is (`zoom:<number>`), so the rules
  of docs/CALLS.md hold for it: one call a screen, a doorbell goes first (nothing of the house goes to the meeting meanwhile),
  the keys for camera, microphone and hanging up. No firmware of its own: any screen with the Call tile can do it.

Always one picture goes to the screen: who speaks and has a camera on, else the one shown before. With every camera off it is
a plain card with a name. Zoom cancels the echo of its side, so voice switching starts only for a screen without a canceller.

## Who may connect

`GET /zoom/bridge` on the camera port answers 404 until the file `tessera_zoom_key` stands in Home Assistant's configuration
folder with a key of at least 32 characters, and 403 for a bridge that brings another. One bridge at a time. The link is plain
http on the home network, as the screens' own pictures and voices are.

## Setting it up

The SDK may not be shipped, so everyone downloads it from an app of their own on marketplace.zoom.us: a General app, managed by the
user, with the Meeting SDK, device OAuth and the scopes `meeting:read:list_meetings` and `user:read:zak`, never published.
Then `docker build -t tessera-zoom bridges/zoom`, `run.sh build` once in that image (its head says which folders it wants), and
`bridge.py --app http://<home assistant>:8098 --keys <folder>`. `--only <number>` leaves every other meeting out: use it for tests.

## Measured (2026-12-22, an Intel Mac mini, a played screen with the app's own call code)

| What | Measured |
|---|---|
| From the tap to the meeting | 3.3 s |
| Pictures to the screen | 8.0 to 8.8 a second, 640 x 360 |
| Sound to the screen | 10.1 s in every 10 s |
| The engine's work, from a probe before it | 20 to 37 % of one core |

What it taught: the SDK's microphone never starts when `setExternalAudioSource` comes after `JoinVoip`. Zoom's noise suppression
may take a pure tone away, so test with a voice. Zoom says that a meeting is transcribed when a participant's own notes run.

Not measured yet: a real screen (delay, echo) and a Raspberry Pi. The engine is only built for x86-64 so far.

Proven by: tests/test_zoom_calls.py (the app's side, over a real websocket, without Zoom).
