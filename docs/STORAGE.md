# Storage: the SD card as a part of Tessera

**Status.** The app, the editor and the firmware are here (firmware 0.78.0). Proven on a Guition 4848S040 with a real
card of 16 GB (exFAT), through the app at a home: sending, showing and deleting, 400 photos with a third broken off, a
restart in the middle of a write, a full card, a card pulled out in the middle of a write, and the screensaver that
shows
the album. Not yet on real glass: the power
going off during a write, and a card in the 7-inch, the 10.1-inch and the D1001 (the tables at the end say what is
measured and what is left). The editor shows the tab for a screen that says it can (`storage` in its hello), and offers
the update to one with a slot that can have it (`storage.MIN_FIRMWARE`). "The wire" below is the contract between the
two
halves: it changes here first, for both at once.

Decided (2026-12-12): the tab is arranged by what a thing is for (direction A), the photo album is a part of the core
with `sd_photos` as the tile that shows it, and the card gets a copy of a photo made for the screen, not the original.

A screen with a microSD slot has gigabytes of its own. Storage makes that a base part of the product, like pictures or
settings: the core owns the card, the app and the editor manage it, and everything that wants to keep something on it
(a photo album first) is a consumer with a folder.

## The rules

- **Tessera writes in its own folder.** The core, the app and every plugin write only under `/Tessera/` by themselves.
  Nothing else on the card is ever changed without a person asking for it.
- **A person may do more.** In the Storage tab a person can add a file to any folder and delete any file, each delete
  after a confirmation that names what goes. Files the card's owner put there may be the only copy, so the question
  says so.
- **No formatting.** There is no button, no call and no code for it. A card that cannot be read says how to prepare it
  on a computer.
- **A file is whole or not there.** It is written under another name, checked, and only then given its own.
- **Names and contents never pass through Home Assistant.** Everything that travels as an action or an event ends up in
  its recorder for days (docs/PAGES.md, "A value alone"). Home Assistant carries numbers and a link, no file name.
- **The app keeps no file.** It holds a photo in memory from the upload until the screen has it, writes it nowhere and
  logs no name.
- **The main loop never waits**, and what is on the glass goes before a transfer.

## The words

The tab is **Storage** (Dutch: Opslag). A screen's energy card already has a page with that name, about the home
battery. The two stay apart by where the word may stand:

- In the editor, the tab is Storage and its sentences say **SD card**: "12.9 GB free on the SD card".
- On the glass, storage is never called Storage. A message there says **SD card**. The word belongs to the battery.
- The texts are keys of their own, `editor.storage.*`, next to nothing of `energy.*`.

## The four layers

```
 consumers     the photo album      a plugin's own files      later: sounds, recordings
                     │                      │
 editor        the Storage tab ─────────────┤        web/src/components/storage/
                     │ its own app's API    │
 app           the storage service, one queue per screen   screen_manager/app/storage.py
                     │ a link in one message, the rest over HTTP on port 8098
 firmware      storage_link ── sd_files ── the slot         components/
```

A layer knows only the one below it. The firmware knows files and folders, never an album. The app's service knows jobs,
never a photo. The album knows photos and asks the service to put a file somewhere.

## Firmware

### What the screen says

Its hello and every ping carry a small record beside `steps`:

```json
"storage": {"state": "ready", "fs": "exfat", "mb": 15193, "free_mb": 12902, "n": 3}
```

| Field | What |
|---|---|
| `state` | `empty`, `starting`, `ready` or `unreadable`: the states of `sd_files::State`, without `NO_SLOT`. A card whose room is not counted yet is `starting` |
| `fs` | `fat` or `exfat`, only when ready |
| `mb`, `free_mb` | the size and the free room of the file system, in MB of 1024 x 1024 bytes |
| `n` | goes up with every card that comes up and with every change of its files, so the app knows that a list is old |

The feature `storage` in the hello says that the screen takes jobs (below). A screen with a slot and older firmware has
neither, and the app knows from `boards.json` that its board has the feature `sd_card`: that is how the tab can offer
the update. A screen without a slot says nothing, and has no tab.

A change of the state does not wait for a ping. The screen sends the event `esphome.screen_storage` with `state` and
`n`, nothing more, and the app pings it for the rest.

**Looking after the card costs something, so it has a pace.** Today the slot sleeps until a plugin asks. With storage
the screen looks once, half a minute after it started, so the app knows what is in it. After that:

- a card that is in is asked every ten seconds whether it is still there;
- an empty slot is tried every ten seconds for two minutes after a knock, and once every five minutes otherwise. The app
  knocks every minute while someone has the tab open;
- a plugin that uses the card keeps the slot looking at its own pace, as it does today (docs/SD_CARD.md).

The free room comes from `f_getfree`. FAT32 keeps the number on the card, but when that note is missing it reads its
whole table: 32 GB of it is about 4 MB, so about three seconds at the speed measured so far. exFAT reads a bitmap of
about 64 KB for 16 GB. Both run in the slot's task, once a mount, and are counted along after that.

### The wire

The contract between the firmware (`storage_link`) and the app (`storage.py`). `tests/storage_screen.py` is a screen
that
speaks it, with every fault below, and the app's tests run against it.

**The knock.** The app sends one message through Home Assistant, as any other (`screen_message`, in the session like a
camera's answer):

```json
{"op": "storage", "u": "http://192.0.2.10:8098/storage/<token>"}
```

It says that the app has something to ask, or that a person has the tab open. The screen looks at its slot at once, and
often for the next two minutes (the pace above), and starts asking for jobs at `u`. A knock while it is already busy
with jobs is remembered: when the round it is in ends, the screen asks once more at the link of the last knock, so a
knock that meets the end of a round is never lost. The message is acknowledged as any other, before the work.

**The rest is plain HTTP** between the screen and the app, on the port it already uses for pictures, files and a voice:
HTTP/1.1, one request a connection, `Connection: close`. The app always sends `Content-Length`. The screen may send
`Content-Length` or chunks. How large the pieces are is the side's own business, and no part of the wire: the screen
reads and writes as much at a time as its memory allows (Memory, below), and the app takes any piece as a sign of life.
The token is random, belongs to one screen and is dead two minutes after its last use.

| Request | Answer |
|---|---|
| `GET <u>/next` | `200` with one job as JSON, or `204`: nothing to do, the screen stops asking until the next knock. `404`: the link is dead, as `204` |
| `GET <u>/<id>/file` | `200` with the bytes of a `put`, or `404` when the job was cancelled |
| `POST <u>/<id>` | the screen's answer to a job. `204`, also for a job the app no longer waits for |

One job at a time. The same job may come again when the app heard nothing: each is safe to do twice, as said below.

**A job** has `id` (a short text without a slash), `do`, and a `path` that is absolute on the card, in UTF-8, by the
rules of `storage_wire::path_ok`: no slash, dot or space at the end of a name, because FatFs reads past those and one
folder would have several names. What is ours (`/Tessera` itself, `.part`) is refused whatever its capitals.

| `do` | Also has | A good answer |
|---|---|---|
| `list` | `deep` (true: the folders below it too, at most 4 deep, names from the folder that was asked), `most` (entries) | `application/x-ndjson`, below |
| `put` | `size` (bytes), `crc` (CRC-32 of the bytes as zlib counts it, 8 hex digits) | JSON with `time`, the time of the new file as a list gives it, and `there` true when the same file stood there already |
| `delete` | `c`, `size` and `time` as `list` gave them, `folder` (true: a folder with everything in it, without `size` and `time`) | JSON |
| `head` | `most` (bytes, at most 65536) | `application/octet-stream`: the first bytes of the file, sent as they are read |
| `read` | `most` (bytes) | `application/octet-stream`: the file, sent as it is read. Larger than `most` is `large` |
| `count` | nothing | JSON with `files` and `bytes` of everything in the folder |

**The same card.** Every card that comes up gets a word of its own, another one each time, also after the screen started
again. Every answer names it (`c`), and a job about something that was read of a card gives it back: a `delete`, a
`head`,
a `read` and the `list` of a folder a person opened. The screen does such a job only to that card, and looks again at
every piece of it. So a card that is exchanged while a page still shows the one before, or in the middle of a folder,
loses nothing: the job ends as `changed`, the app forgets what it read, and the person sees the new card. A folder is
never deleted for an app or a screen that names no card.

**An answer in JSON** (`application/json`) is `{"ok": true, "free_mb": 12902, "n": 4, "c": "5eed9c1b"}` with what the
table adds, or
`{"ok": false, "why": "full", "free_mb": 3, "n": 4}`. `free_mb` and `n` are the record's, as they are after the job, and
may be left out when there is no card. Any job can answer with a failure in JSON, so the content type says which it is.

**A list** is sent as the folder is read, one JSON object a line, and never stands in the screen's memory whole:

```
{"n": "IMG_2041.jpg", "s": 251904, "t": 1535406592}
{"n": "Holiday", "d": 1, "t": 1535406590}
{"ok": true, "more": false, "free_mb": 12902, "n": 4}
```

`n` is the name, `s` the bytes, `d` is 1 for a folder, `t` the time of change as FAT keeps it: its date times 65536 plus
its time, one whole number. The app shows it as a date and gives it back unchanged in a `delete`. The last line is the
JSON answer. A list without it broke off. `more` is true when there was more than `most`. Hidden files (a name that
starts with a dot) and `/Tessera/.part` are left out.

**Why a job fails:**

| `why` | When |
|---|---|
| `gone` | no card, or it was taken out during the job |
| `missing` | no such file or folder. A `delete` of something that is not there is `missing`, which the app takes as done. A file inside a folder that FatFs lists and cannot find (a name of more than 255 bytes) is `card`: the folder stays |
| `full` | a `put` that would leave less than 64 MB free |
| `exists` | a `put` whose name is taken. A name that holds a file of the same size and the same CRC is `ok`: the app asked twice |
| `changed` | a `delete` whose file has another size or time, and any job whose `c` is another card than the one that is in |
| `broken` | the bytes of a `put` broke off, or do not match `crc` as they came |
| `card` | the card refused a write or a read, or the read back does not match |
| `large` | a `read` over `most`. Never for want of memory: no job needs a whole file in it |
| `busy` | the screen has no memory for a job now, or still counts the room on a card that just came up. The app asks the same again after a few seconds |
| `unknown` | a `do` this firmware does not know |

**Time.** The app takes a screen for gone after 30 seconds without a byte either way, and after 60 during a `put`: there
the glass goes first, and an ESP32-S3 may need 11 seconds for one large photo. After the last byte of a `put` it waits
for the read back as long as the file takes at 250 KB a second, and those 60 seconds more. A `count` and a `delete` of a
folder get two minutes. Then it knocks again, with the same job.

**Who can read and change it.** The link is plain HTTP on the home's own network, as the pictures and the voice are.
The token keeps out who does not know it. Someone who can read the network's traffic can see the files that go over it,
and someone who can change it can make up a job, a `delete` too. Neither gets further than this card: no job leaves it,
and
none formats or overwrites.

The rest is HTTP and not actions for three reasons: names stay out of the recorder, an action holds 4 KB (`MAX_MESSAGE`)
while a folder's list is far larger, and a photo is larger still.

### A put, step by step

1. The app names a free path from the folder's list. The screen never overwrites: a name that is taken is `exists`.
2. The screen refuses when less than the file plus a reserve of 64 MB would stay free.
3. It writes to `/Tessera/.part/<id>`, a piece at a time straight from the socket. The file is never whole in memory,
   so its size does not matter. Between two pieces the task answers whatever else waits: a photo for the glass goes
   before a transfer.
4. It closes the file, opens it again, reads it back and compares the checksum. A card that lies about what it wrote,
   which worn and fake cards do, is caught here.
5. It makes the folders and renames the file to its own name. Only now does the file exist for anyone.
6. What stands in `/Tessera/.part/` before a transfer is from one that broke off, and is deleted before the next one
   starts. This is the one thing the screen deletes by itself.
7. A file that is cancelled while the screen already has all of it can still make it to the card. Then the answer says
   so, and the app deletes that one file again.

A card pulled out or a power cut in the middle leaves at most a piece in `.part`. FAT keeps no journal, so a cut in the
very moment of a rename can still damage the folder that is being written, which is ours. That is why this has to be
proven on a real card before anyone's photos are near it (below).

### Memory

The smallest screen with a slot decides how a job is done, not the largest. A Guition 4848S040 (an ESP32-S3) was
measured on 2026-12-12 while it read photos from a card: PSRAM went down to 2.2 MB free, and the memory inside the chip
was mostly 66 to 88 KB free and 43 KB at its lowest. An ESP32-P4 kept at least 17 MB of PSRAM (docs/SD_CARD.md). So:

- **No job holds a whole file or a whole list**, on any board. What comes from the card goes to the socket piece by
  piece, and the other way round, and a checksum is counted along.
- **One buffer inside the chip, and only for the work at hand.** The card is read and written through memory inside the
  chip (its SPI works by DMA), and that is what an S3 has little of. The slot takes 8 KB for it (`STRIDE` in
  `sd_card.cpp`) when there is work and gives it back after, for a photo and for storage alike. One task serves the
  card,
  so there is never a second.
- **The size of a piece belongs to the board**, as the pins of its slot do: 8 KB by default, and larger only on a board
  where a measurement says that it is faster and the memory is there. It is written nowhere in the app.
- **A round leaves nothing behind.** Its buffer, its task and its connection go with it, also when a card is pulled or a
  person stops a file halfway. On a PC a hundred rounds of everything, a third of them broken off, left the same number
  of
  bytes and open files as before (`tests/test_storage_link.py`, `Memory`). The same has to be measured on the screen.
- **A job that finds no memory says `busy`**, and the app asks again. It is not a failure of the file, and the screen
  never
  falls silent over it.

This is also why the album keeps a copy made for the screen. On that S3 a photo of 24 megapixels takes 7 to 11 s, and a
progressive one of 36 megapixels does not fit at all. The copy for its 480 x 480 glass is
baseline and was 27 to 129 KB in a trial with 18 photos.

### Deleting

A delete names the size and the time it saw. A person looks at a list, someone swaps the card, and another file has the
same name: then nothing is deleted and the app reads the folder again. A folder is deleted from the inside out, and
stops at the first file that fails. Hidden files a computer left (`._IMG_1.jpg`) go along with the folder they are in.

### The seam

Two tasks share the work, and one small interface stands between them.

| | Has | Knows |
|---|---|---|
| `storage_link` (a task only while there are jobs) | the network | the wire, every step and every rule of this page |
| the slot, `components/sd_card` (its own task) | the card, FatFs, the buffer inside the chip | pins, a card that comes and goes, photos for the glass |

`storage_volume.h` is what the one asks of the other: look at a file, open, read, write and close one, walk a folder,
make
one, rename, remove. `Slot::with` runs such a piece of work, at most 8 KB or two dozen names, on the slot's task and
comes back when it is done. So a connection that stalls holds no card, a photo for the glass goes between two pieces of
a transfer, and the rules run on a PC with a folder for a card (`tests/test_storage_link.py`), against the app's own
service. A slot that says nothing of `seen()` is one that only reads, and its screen does not claim the feature.

### Negotiation

Every step is additive. The hello's record and feature are new keys that an older app ignores. The app sends the op
`storage` only to a screen that names the feature, so older firmware never sees it. No protocol number changes.

### Files

| File | What changes |
|---|---|
| `components/smart_display/storage_wire.h` | A job as it comes, an answer as it goes, the checksum, what no job may touch, the pace. Pure: `tests/test_storage_wire.cpp` |
| `components/smart_display/storage_link.h`, `.cpp` | The task and each job, step by step. Only in a build with a slot (`USE_SD_CARD`). `tests/test_storage_link.py` runs it against the app's service |
| `components/smart_display/storage_hello.h`, `.cpp` | The record and the feature in the hello and the ping |
| `components/smart_display/storage_volume.h`, `sd_files.h` | The seam: `Volume`, and what `Slot` gains for it |
| `components/sd_card/sd_card.cpp`, `.h` | `Volume` on FatFs, `with`, `look`, the free room, the count |
| `components/smart_display/http_get.h` | A POST with a chunked body, which a screen's voice uses too |
| `components/smart_display/receive_answers.h`, `packages/core.yaml`, `packages/features/camera.yaml` | The op `storage`, the event, the hello, the tick |
| `docs/SD_CARD.md`, `docs/ARCHITECTURE.md` | "Read only" becomes the rules above; storage becomes a layer on the map |

A board without a slot compiles none of it. The boards with a slot are ESP32-P4 and, with the Guition 4848S040,
ESP32-S3, all with 16 MB of flash. What is written here holds for both, and nothing in this layer asks which chip it
is on. The 4 MB boards are not touched.

### Risks

| Risk | What is done about it |
|---|---|
| A write damages a person's card | Own folder only, write then rename, read back, no overwriting, no formatting |
| The glass stutters while a transfer runs | The slot's task runs under the main loop, in small pieces, the glass first. To be measured on both chips: an S3 draws its glass from the same PSRAM the rest of the screen works in |
| An ESP32-S3 runs out of memory, its Wi-Fi first | One buffer, no whole file, and a job that waits (Memory). To be measured: the least free memory inside the chip during 100 photos |
| Wi-Fi is slow or drops | The card has a controller of its own, on a P4 and on an S3; a broken transfer starts over for that one file, the app tries twice |
| Looking for a card that is not there fills the log | The pace above |
| A worn or fake card | The read back, with a message that names the card and not the app |

## App

`screen_manager/app/storage.py` is one service with one queue per screen. It knows nothing of photos.

- **The state** of each screen from its hello and pings, in the inventory as `storage`, and on the event stream as it
  changes. The last known state stays while a screen is offline, marked as such.
- **The queue.** Jobs go one by one: first what a person waits for (a list, a small picture), then deletes, then puts. A
  file on its way is `receiving` (from the browser), `making` (a photo), `waiting`, `sending` (with the bytes the screen
  took), `checking`, `done` or `failed` with one reason. Progress is counted where the bytes are served, so the screen
  reports nothing in between.
- **Names for the browser.** A list gives each file a key, and the page asks for a picture or a delete by that key, so
  no
  file name stands in an address. A key belongs to the path, the size and the time: of a file that changed it is no key
  any more, and the page reads the list again.
- **What can go wrong has one name each**, and every name has one sentence and one next step in the editor:

| Reason | When | What the person can do |
|---|---|---|
| `full` | not enough room with the reserve | delete something, or a larger card |
| `gone` | the card was taken out | put it back: what was waiting goes on |
| `offline` | no answer for 30 seconds | nothing: it goes on when the screen is back, as long as the tab is open |
| `unreadable` | the file cannot be read as a photo | skipped, the rest goes on |
| `card` | the read back differs, or the card refuses a write | the card is worn, locked or fake |
| `changed` | the file was replaced since the list | look again, the list is already fresh |

- **The bytes.** The editor sends a file in pieces of 1 MB, because Home Assistant's Supervisor holds each request of an
  app's page in memory and refuses one over 16 MB. The browser sends the next file only when the one before is on the
  card, with one ready behind it. So the app holds at most two files per screen, in memory, at most 50 MB each, and
  forgets a file the moment the screen says `ok`, or when its page has been away for two minutes. A closed tab ends what
  was not sent yet, and the tab says so.
- **The links** are the service's own, beside the picture links on port 8098 (The wire). The store of `screen_files.py`
  is not used: its names are no secret and it keeps what it gets.
- **The log** counts: "3 files, 812 KB, to one screen". Never a name.

The wire to the screen is plain HTTP on the LAN, as the camera pictures are. Someone who can read the network between
the
app and the screen can read a photo on its way, and only then.

| File | What changes |
|---|---|
| `screen_manager/app/storage.py` | The service, the queue, the links. Test: `tests/test_storage.py`, with `tests/storage_screen.py` as a screen that is full, gone, away, silent and wrong |
| `screen_manager/app/picture_links.py` | The routes `/storage/...` on the port's app; its limit of 1 KB a request does not hold for them |
| `screen_manager/app/page_delivery.py` | `storage_of(answer)` beside `steps_of`, read at every ping |
| `screen_manager/app/routes/storage.py` | Under `/api/screens/{id}/storage`: the overview, `photos`, `files`, `count`, `small/<key>` and `large/<key>`, `delete`, `look` (the tab is open) and `uploads`. A list and a delete are a POST, so no name stands in an address. The event `esphome.screen_storage`, and the record in the inventory |
| `screen_manager/app/photo_album.py` | The first consumer, below |

Risks: memory on a small Raspberry Pi (a HEIC of 50 megapixels is 150 MB while it is decoded, so one photo at a time for
the whole app, not per screen), and two people with the same tab open (each page shows what it sends itself, and the
app puts the files in one line).

## Editor

A fourth tab of a screen, **Storage**, after Plugins, on every board with the feature `sd_card`, also when the slot is
empty. A board without a slot and a preview screen do not have it. On a phone it is a row in the **···** menu, where
Screen settings and Plugins are, and opens as they do.

It is direction A of three that were drawn:

| Direction | The heart of the page | For | Against |
|---|---|---|---|
| **A. By what it is for** (chosen) | The room on the card, then a row per consumer: Photos, the plugins that keep something, and Other files. A row opens its own page: photos as pictures, files as a list | The editor's own pattern (docs/PAGES.md, "Pages of parts"), so it works on a phone as it is. Grows by a row. What is Tessera's and what is yours is clear before anyone deletes | Two taps to a photo |
| **B. The photos are the page** | The pictures at once, the room as a line above them, the files behind a key | Fastest for the one thing that exists today | The album is the storage again. A second consumer has no natural place |
| **C. A file manager** | Folders on the left, a list on the right, as on a computer | Everything in one place, quick for who knows files | Busy, folders called `Tessera/photos` mean nothing to most people, and on a phone it is a different page |

A also takes the best of B: the row of Photos shows the latest pictures, so the page is not a list of words.

What every direction shares:

- **The room.** One bar, with what each consumer takes, and one sentence: "12.9 GB free of 14.8 GB". It turns amber at
  90 % and red when a photo no longer fits. Sizes are counted in 1024s and written as GB, as the card's own number on
  a computer.
- **Add.** One key, and the whole page takes a drop. In Photos it makes photos ready for the screen; in a folder it
  copies the file as it is.
- **Sending** is a card at the foot of the page with one line per file, its progress and a cross, and the same card on
  every part of the tab, so one can look around meanwhile. Cancel takes away what was not sent yet and leaves what is on
  the card.
- **Deleting** asks with the editor's own question (`useConfirm`): what goes, and for a file that is not Tessera's, that
  it may be the only copy. Several at once by choosing them first.
- **Nothing to see is an answer too**: an empty slot invites, an unreadable card says how to prepare it, old firmware
  offers the update with the editor's own Update key, an offline screen shows the last known numbers, in grey. It shows
  no pictures then, because the app has none: they are on the card.

Small pictures come from the photo itself: a camera, a phone and the app's own conversion put a small one in the first
kilobytes of a JPEG (EXIF). The app asks the screen for the head of the files that are in view, 32 KB each for our own
and up to 64 KB for others. It keeps these small pictures in memory for ten minutes, so going back and forth asks the
screen nothing, and writes none of them anywhere. A photo without one shows an icon.

| File | What changes |
|---|---|
| `web/src/components/StorageTab.vue`, `web/src/components/storage/` | The tab: `StorageRoom`, `StoragePhotos`, `StorageFiles`, `StorageSending`, `StorageInvite` (a card that cannot be shown, and what to do), `StorageLook` (one photo, large). On `PartLink` and `PartHead` |
| `web/src/stores/storage.ts`, `web/src/model/storage.ts` | The state, the uploads; the sizes, the bar and the words, with a test |
| `web/src/stores/ui.ts`, `web/src/components/ScreenView.vue` | `tab` gets `"storage"`, `?storage=<part>` as `?settings=<part>`, the tab, the phone's menu row |
| `web/src/model/settings-parts.ts`, `ui-icons.json` | The icons and colours of the rows |
| `screen_manager/translations/*.json` | `editor.storage.*` in every language |

Risk: four tabs need more room in the head than three. They already become icons under 900 px; the width where that
happens has to be measured again, in German first.

## Consumers

Each consumer has one folder, `/Tessera/<consumer>/`. Today's names: `photos` is the core's. A plugin's folder is its
id. The core's names are reserved in the plugin manifest's check, so no plugin can be called `photos`. FAT does not tell
capitals apart, so the check does not either. The editor shows a consumer's own name and icon, never the folder.

### A small API for plugins

```cpp
// Members of a tile, a card or the plugin, as Folder and File are. Paths are from the plugin's own folder:
// "2026/log.json" is /Tessera/<plugin id>/2026/log.json, and nothing leads out of it.
tessera::sd::Store store_;
store_.write("log.json", bytes, size, [this](tessera::sd::Wrote how) { ... });  // DONE, FULL, NO_CARD, FAILED
store_.remove("old.json", [this](bool ok) { ... });
store_.room();       // free bytes, 0 without a card
store_.address("a.jpg");   // for ui::set_picture
```

Reading stays as it is: a plugin may list and read the whole card. Writing is new and takes a word in the plugin's
manifest (`storage: write`), which its page in the store shows. A plugin's write replaces its own file of that name, in
the same way as a put: written beside it, checked, renamed. At most 1 MB a file from memory. When the plugin is removed
from a screen its files stay, and the Storage tab shows them as "left by ..." with a key to delete them.

This goes in an API version of its own, after the core's own writing has proven itself on cards.

### The photo album

1. A person drops photos on the tab, or chooses them on a phone.
2. The app makes each one ready, once: it opens it (HEIC through `pillow-heif`, which the app already ships for the
   screensaver, PNG, WebP, JPEG), turns it the right way up, scales it so that it fills the glass when the screen hangs
   the way the photo was taken, and no larger, and writes a **baseline** JPEG with a small picture inside. Nothing is
   cropped: how a photo meets its place stays the choice of who shows it. Where it was taken and with what is left out.
3. The service puts it in `/Tessera/photos/`, and the app forgets it.
4. The screen shows it from the card, with or without a network.

For a screen of 1280 x 800 such a photo is some 250 KB, where the original is 5 MB. Originals were measured at 3.5 s to
read and 3.5 s to decode (docs/SD_CARD.md); at a twentieth of the bytes and the pixels this should be well under half a
second. That is an expectation until it is measured.

Photos someone put on the card with a computer stay where they are and keep working. The tab shows them under Other
files; it does not move or convert them.

### Core or plugin?

**The album is core, and the plugin `sd_photos` stays as the tile that shows it.** Two questions hide in this one, and
they have different answers.

*Who makes and keeps the photos?* The core. Making a photo ready needs the app (HEIC, the size of the glass, the queue,
the tab), and a plugin has no code in the app. If the plugin owned the folder, the tab would be empty until someone
found the plugin, and the first thing a person wants to do with a card would need a build first.

*Who shows them?* For the screensaver, the core as well. It already has a Photos step, with a folder of Home
Assistant's media, an order, a fit and a clock (docs/SCREENSAVER.md). The card becomes a second place to take photos
from in that step: one question, "Where are the photos?", instead of two photo screensavers with settings of their own.
It also works when the network is gone, which that step cannot do now. For a tile, the plugin: a tile of photos is a
taste, costs flash on every screen that does not use it, and works today.

| | Album all core | Album core, tile plugin (chosen) | All in `sd_photos` |
|---|---|---|---|
| Photos on the screen without a build | yes | yes, as the screensaver | no |
| Ways to show photos in standby | one | one | two |
| Firmware on a board with a slot | more: a tile for everyone | a source for the step that is there | none |
| `sd_photos` | goes | stays, its folder starts at `/Tessera/photos`, its own screensaver step retires | becomes the product |
| Released | with the app | the album with the app, the tile by itself | by itself |

The plugin's screensaver keeps working for who has it. It is no longer offered once the core's step can read the card.
The address `sd:/...` of a picture, which only plugins have today (`plugin_host.cpp`), moves to the shared picture
loader for this, so the core's step and a plugin's place read the card in one way.

## Looking at it without a screen

`diagnostics/storage_demo.py` runs the app and the editor with four made-up screens: one with a card full of photos and
files, one without a card, one with an empty card and one with older firmware. They speak the wire, so everything in the
tab works, and a request to the port beside it pulls a card, fills it, makes it unreadable or takes a screen away (its
head lists them).

## The order to build it in

Each step is of use by itself and can be released by itself.

1. **The screen says what it has**, the app shows it: the tab with the room, the empty slot, the unreadable card, the
   update. Only reading, so no risk to a card.
2. **Looking**: lists, small pictures, one file to see.
3. **Writing**, behind the proof below: photos in, files in, deleting.
4. **The screensaver's Photos step from the card**, and `sd_photos` starting in the same folder.
5. **Plugins write**, in an API version of their own.

## What was measured: nothing stays behind

A job that is done, stopped or broken off leaves no file, no picture, no link and no line in a queue, on any side.

| Side | What was done | Before | After |
|---|---|---|---|
| The app as a process, in its own Linux image (aarch64) | 210 photos of 12 megapixels, one after the other, a sixth of them HEIC | 72 MB | 89 MB, and 87 after the first 60; some 200 MB at the most while a photo is made ready |
| The app's own memory (`test_a_hundred_photos_leave_nothing_in_the_app`) | 100 photos of 1.4 MB: a quarter goes well, a quarter is stopped, a quarter's page is closed, a quarter's screen goes away | | 10 to 20 KB more, no job, no file, no key, no small picture, no link |
| The screen's link on a PC (`tests/test_storage_link.py`, `Memory`) | 100 rounds: photos in, shown, counted and deleted, a third with the card pulled, a third stopped, a third with the app gone and started anew | | the same bytes to the byte, and the same open files |
| The editor (`web/tests/storage.spec.ts`) | three photos sent, then the tab closed for five minutes | | no file, no picture, no timer, and nothing asked any more |

What was read of a card (lists, small pictures) the app keeps for ten minutes after the last person looked, and then
lets it go.

On the screen itself (Guition 4848S040, an ESP32-S3, 2026-12-13, through the real app and Home Assistant, with the
screensaver showing the card's photos):

| What | Free inside the chip before | Lowest during it | A quarter of an hour later |
|---|---|---|---|
| 100 photos in 134 s: 67 arrived, 33 broken off before, during and after the sending | 86.4 KB | 59.1 KB | 86.3 KB |
| Files of 8 MB, one after the other (some 33 s each, 250 KB a second), and the card pulled out 14 s into the fourth | 80.9 KB | 46.1 KB | 83.3 KB (after five minutes) |

After the card was pulled the screen went on without a restart, the app said at once that the card was gone and kept the
file waiting, and the screensaver went from the photos to the clock. In another screen (a Guition 4.3, an ESP32-P4) the
same card showed every file it had before, with the same size and time, four photos of 3 to 5 MB that read the same, and
the three new files that were done. The file that broke off was gone, and once the trial's files were deleted the free
room was what it had been to the MB.

Until 2026-12-13 the app kept 110 to 280 MB after iPhone photos (HEIC): the decoder's buffers stayed with Linux's
allocator. `app_memory.large_apart` takes large blocks apart from the small ones, so they go back at once.

## What has to be proven on real glass

A build and a test on a PC prove none of these.

| What | How | Good when |
|---|---|---|
| Writing is safe | A copy of a real card. 500 puts with the power cut at random moments, then a check of the card on a computer, FAT32 and exFAT, on a P4 and on an S3 | Every file that was there before is bit for bit the same, and only `.part` holds leftovers |
| Pulling the card, more often (once during a put: above) | During a put, a rename and a delete, 20 times each | The screen goes on, the app says `gone`, the next card works |
| The glass during a transfer | 100 photos while a live camera is on the page, then while one turns pages, filmed | No stutter that is not there without the transfer, no lost frames in the panel's count |
| Wi-Fi during a transfer | A P4 board with its Wi-Fi chip and an S3 board, 100 photos each | Values keep coming, no reconnect |
| The speed | A 250 KB and a 5 MB file, each way | Written here. A guess until then: 2 photos a second |
| The free room | FAT32 of 32 GB without its note, exFAT of 64 GB | The main loop's longest pause does not change; the number matches a computer's |
| An empty slot without a detect pin | A night with nothing in it | The log stays quiet, no reset |
| A converted photo on the glass | The same photo, as it came and converted | The right way up, no difference one sees at arm's length, shown within half a second |
| A second card | Every board with a slot that has not had a card in it yet (docs/SD_CARD.md, "Which boards") | One put, one list, one delete |

## What this does not do

- No formatting, no partitions, no repair of a damaged card.
- No network drive: the card is not shared on the network and not in Home Assistant's media browser.
- No sync between screens. An album sent to two screens is sent twice.
- No backup. The card is in a wall; the tab says once that a converted photo is a copy for the screen, not the original.
