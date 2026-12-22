# A Zoom meeting on a screen

An experiment, off for everyone: a screen joins a Zoom meeting that its owner planned, from the Call tile's list, with its
own camera and microphone. It works for meetings of one Zoom account alone, the one that made the Zoom app below.

## The parts

- **The engine** (`bridges/zoom/engine.cpp`): one meeting, with Zoom's Meeting SDK for Linux. It starts the meeting as its host,
  hands on one picture of who is in it (`mosaic.h`) and the mix of the voices, and sends the screen's camera and voice. It stores nothing.
- **The bridge** (`bridges/zoom/bridge.py`): reads the account's upcoming meetings, runs the engine while a screen is in one, and
  holds a websocket to the app. It opens no port on the network.
- **The app** (`screen_manager/app/zoom_calls.py`): a meeting is an end of a call as a screen is (`zoom:<number>`), so the rules
  of docs/CALLS.md hold for it: one call a screen, a doorbell goes first (nothing of the house goes to the meeting meanwhile),
  the keys for camera, microphone and hanging up. No firmware of its own: any screen with the Call tile can do it.

Always one picture goes to the screen, 640 x 360: one other person fills it, two to nine stand in a grid with their names and a
rim around who speaks, and someone without a camera has a plain place with the name. With more than nine, who speaks takes the
last place. A screen that somebody shares goes before all that: 1280 x 720, at most four a second, with up to four people in a strip
beside it, so nothing of it is covered and its text can be read. Zoom cancels the echo of its side, so voice switching starts only for a screen without a canceller.

## Who may connect

`GET /zoom/bridge` on the camera port answers 404 until the file `tessera_zoom_key` stands in Home Assistant's configuration
folder with a key of at least 32 characters, and 403 for a bridge that brings another. One bridge at a time. The link is plain
http on the home network, as the screens' own pictures and voices are.

## Started on a computer first

A bridge that opens the meeting is its host and gets the picture and the sound at once. In a meeting its owner opened elsewhere the
host is there, and the SDK refuses them (`CanStartRawRecording` 12, no permission). The engine then asks the host, Zoom shows them the
question, and the screen says to allow it; after that the picture comes within a second.

## Pinning

A tap on the picture of a live call goes to the app as `esphome.screen_call` with `action` `tap` and `to` `x,y,w,h` (the finger's
place in the picture's room, and that room). `zoom_calls.tapped` makes it thousandths of the picture and the engine, which alone
knows who stands where (`mosaic.h`, `hit`), pins that person over all of the picture, or the shared screen without the people
beside it. The next tap lets go, and so does the end of that share or that person leaving. A call between screens ignores it.

## On Home Assistant

The bridge is a Home Assistant app with a page of its own (`setup.py`, `setup.html`): `bridges/zoom/pack.sh <local apps folder>/tessera_zoom`
makes its folder, and Home Assistant builds it. The page walks its owner through four steps, once:

1. **A Zoom app of one's own**, an empty General app on marketplace.zoom.us that takes its settings from `manifest.json` ("Manage manifest"):
   private, managed by the user, with the Meeting SDK, device OAuth and the scopes `meeting:read:list_meetings` and `user:read:zak`, never published.
2. **Its Client ID and Client secret.** Zoom is asked for a sign-in code with them at once, so wrong ones are never kept.
3. **Zoom's Meeting SDK**, which may not be shipped, so the image holds nothing of it: its owner downloads **Linux-all** from their own app
   and puts it on the page, which sends it in parts of 4 MB (proxies refuse a large upload). The app unpacks the half for its chip and builds the engine. After an update of the app
   it builds the engine again by itself.
4. **Signing in**, with a code in the browser (device OAuth), which needs no address of Home Assistant that Zoom can reach.

After that it tries the SDK's sign-in without opening a meeting, and the page says how it stands and which meetings may show.
Only Home Assistant's proxy may open the page, and no secret or token ever goes to it. The secret and the tokens stand in the
app's data folder, so in its backups; the SDK and the engine are left out of those. The app makes `tessera_zoom_key` itself.

**The SDK has to be 7.2 or later.** The arm64 SDK of 7.1.0 and 7.1.5 never answers a sign-in (`SDKAuth` returns 0 and nothing
follows), as [others found too](https://devforum.zoom.us/t/linux-arm64-meeting-sdk-7-1-0-7-1-5-sdkauth-never-calls-back-7-0-5-arm64-and-7-1-5-x86-64-work/146972);
7.2.6 went into a meeting on an emulated arm64. The page refuses an older one.

## Beside Home Assistant

`docker build -t tessera-zoom bridges/zoom`, `run.sh build` once in that image (its head says which folders it wants), and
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

A Guition 10.1 in a call of 140 seconds: 8.2 pictures a second to the screen and 7.9 from its camera. Not measured yet: the delay,
the echo, a real meeting in the grid and a Raspberry Pi.

Proven by: tests/test_zoom_calls.py (the app's side, over a real websocket, without Zoom), tests/test_zoom_setup.py (the
bridge's page, with a played Zoom) and tests/test_zoom_mosaic.cpp (the grid).
