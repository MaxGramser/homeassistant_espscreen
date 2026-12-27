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
  the keys for camera, microphone and hanging up. Any screen with the Call tile can do it.
- **The panel** (`components/smart_display/module_zoom_room.cpp`, with `zoom_people.h`): who is in the meeting, on the screen. A
  part of the module `call`, for firmware that says `call_room` in its hello.

Always one picture goes to the screen, 640 x 360: one other person fills it, two to nine stand in a grid with their names and a
rim around who speaks, and someone without a camera has a plain place with the name. With more than nine, who speaks takes the
last place. A screen that somebody shares goes before all that: 1280 x 720, at most four a second, with up to four people in a strip
beside it, so nothing of it is covered and its text can be read. Only on x86_64: see "A shared screen on ARM". Zoom cancels the echo of its side, so voice switching starts only for a screen without a canceller.

## Who may connect

`GET /zoom/bridge` on the camera port answers 404 until the file `tessera_zoom_key` stands in Home Assistant's configuration
folder with a key of at least 32 characters, and 403 for a bridge that brings another. One bridge at a time. The link is plain
http on the home network, as the screens' own pictures and voices are.

## Started on a computer first

A bridge that opens the meeting is its host and gets the picture and the sound at once. In a meeting its owner opened elsewhere the
host is there, and the SDK refuses them (`CanStartRawRecording` 12, no permission). The engine then asks the host, Zoom shows them the
question, and the screen says to allow it; after that the picture comes within a second. An account that allows local recording
by itself never shows the question: the picture then comes about three seconds after joining.

## Pinning

A tap on the picture of a live call goes to the app as `esphome.screen_call` with `action` `tap` and `to` `x,y,w,h` (the finger's
place in the picture's room, and that room). `zoom_calls.tapped` makes it thousandths of the picture and the engine, which alone
knows who stands where (`mosaic.h`, `hit`), pins that person over all of the picture, or the shared screen without the people
beside it. The next tap lets go, and so does the end of that share or that person leaving. A call between screens ignores it.

## The panel

A meeting has one key more than a call between screens: the people, with how many there are, in the accent while somebody waits
to be let in. It opens a panel beside the picture, or under it on glass that stands. The panel takes a part of the picture's
room and never lies over it, because what lies over a live picture stops it: the view is made again and only the picture's stream
starts anew (`view_again` in `module_call.cpp`), while the voice and the call go on.

| On the panel | What it does |
|---|---|
| Everyone, Speaker | The grid, or only who speaks. Either one lets go of a pin |
| A person | Pins them, and lets go at the next tap |
| Their microphone, for a host | Mutes them, which shows at once, or asks them to turn it on, which only they can do ("Asked to unmute") |
| The check of who waits, for a host | Lets them in |
| Mute everyone, for a host | All microphones but this screen's |

On a small glass the column has no room for every key. Then the two small keys of a call leave it, and the sound too where even
keys of 9 mm do not fit, and the panel shows the people alone: its head has a key to a submenu with the views, what mutes everyone and those keys, each with a
check when it is on, and a key back. What decides is whether they fit, never the board (`small` in `module_call.cpp`, `build`).

Who waits stands first. The screen's own microphone key also mutes it in Zoom, so the others see it.

**The messages.** The engine says who is there when that changes (`P`: "host view", then "id flags name" a person), the bridge
hands it on as `people`, and the app sends the op `room` in parts of 20 people, at most 60 with the whole number beside them:

`{"v":1,"op":"room","k":<call>,"h":1,"w":"all|speaker|share","t":5,"r":[{"id":7,"f":3,"n":"Name"}],"p":0,"more":0}`

The flags `f` add up: 1 microphone on, 2 camera on, 4 raised a hand, 8 speaks, 16 host, 32 waits, 64 pinned. A finger goes back
as `esphome.screen_call` with `action` `zoom` and `to` "what who" (`DEEDS` in `zoom_calls.py`); the app hands on nothing else.
A call whose `live` message carries `zm` 1 has a meeting at its other end.

## The next meeting

A Call tile set to **The next Zoom meeting** (`call_to` is `zoom`; the editor offers it while a bridge is connected) says which
meeting comes and when: "In 12 min · Planning", the time of day when it is over an hour away, "Now" until half an hour after its
start. A tap joins it, and with no meeting in the next twelve hours opens the list. The app writes the line in the screen's
language and sends it only when it changes (`zoom_tile_loop`, the op `room` with `nx` and `go`).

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
the echo.

A full meeting on a Home Assistant Yellow (arm64, four cores, 8 GB): eleven played participants, each a Zoom client with a moving
camera, taking turns to speak, and a Guition 10.1 watching with its own microphone and camera off. Percentages are of the whole Yellow.

| What | One other person | Eleven others, nine in the grid |
|---|---|---|
| The Zoom app | 9 to 16 %, 211 MB | 19 to 27 %, 272 MB |
| The Tessera app | at most 32 % | 18 to 28 % |
| Pictures on the glass | 9 to 10 a second | 9.5 to 9.9 a second, none skipped |

So the most in one picture is nine (`mosaic::MOST`), and only those nine cameras are asked of Zoom, at 180p: more people in the meeting
cost no more pictures. A larger grid would not read on the glass either.

## A shared screen on ARM

Zoom's arm64 SDK tells nothing of a shared screen (7.2.6, measured 2026-12-22 on a Yellow): `onSharingStatus` never comes,
`GetViewableSharingUserList` stays empty and `GetSharingSourceInfoList` gives nothing for anyone, while x86_64 clients in the same
meeting saw it and the same engine on x86_64 showed it. Zoom's staff [confirmed that for 7.0.5](https://devforum.zoom.us/t/screenshare-issues-on-7-0-5/144540).
On a Raspberry Pi or a Yellow the picture therefore stays the people, and the setup page says so. A bridge on an x86_64 computer does show it. Try
again with every new SDK.

## In an automation

Zoom is a source of signals ([SIGNALS.md](SIGNALS.md)), declared in `zoom_calls.py` (`SIGNALS`): Home Assistant hears when a
meeting of yours comes, and an automation can bring a screen into it. **Events, Zoom** in the editor (there in a home with a
bridge) builds one: when, a word of the title, something that must be on, the screen, and what it goes in with. By hand:

```yaml
triggers:
  - trigger: event
    event_type: esp_screens_event
    event_data:
      source: zoom
      event: planned
conditions:
  - condition: template
    value_template: "{{ 'voice-over' in trigger.event.data.title | lower }}"
  - condition: state
    entity_id: light.studio
    state: "on"
actions:
  - event: esp_screens_action
    event_data:
      source: zoom
      action: join
      meeting: "{{ trigger.event.data.meeting }}"
      screen: studio-screen
```

Every event has `title`, `meeting` (its number) and `start`:

| `event` | When |
|---|---|
| `planned` | Its planned time comes, whether or not somebody is in it. For a meeting you host, which often starts only once you are there |
| `started` | Somebody is in it: Zoom's own list of running meetings, which the bridge reads every 15 seconds |
| `ended` | It left that list |

What ran before the app did, and a planned time over two minutes ago, are not told: a restart brings no screen in twice. An
automation may hear both `planned` and `started`: a screen in a call stays in it.

`join` brings one screen in, and `leave` takes the screens it names, or all, out again; it ends no other call.

| Field of `join` | What it does |
|---|---|
| `screen` | One screen: its device name, the name Home Assistant shows, or a room with one screen that can. Required |
| `meeting` | The meeting's number, or `next` (also when empty). It must be one of your own in the list of these hours |
| `microphone`, `speaker`, `camera` | `true` turns it on as the screen goes in. Left out, each is **off** |

Off is the default because nobody touched that screen: it wakes, shows the meeting, and hears and sends nothing until a finger
turns a key on. The screen gets that with the call itself (`mu` in the op `call`: 1 microphone, 2 sound, 4 camera), before a
sound is sent, and Zoom shows the microphone as muted. A firmware that does not know `mu` is not asked to join, for it would
open its microphone. After the call the screen's keys stand as before. What could not be done is in the app's log.

Proven by: tests/test_zoom_calls.py (the app's side, over a real websocket, without Zoom, and that all four parts name the same
flags and deeds), tests/test_zoom_people.cpp (the people a screen keeps), `tools/render/run.py <board> --only zoom` (the panel), tests/test_zoom_setup.py (the
bridge's page, with a played Zoom) and tests/test_zoom_mosaic.cpp (the grid).
