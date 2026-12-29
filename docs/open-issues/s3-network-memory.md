# An ESP32-S3 screen runs out of the memory inside the chip, and what fills it is not proven

Open since 2026-12-28. Three ESP32-S3 screens restarted by themselves because a request for memory inside the chip
found none. Requests that crashed them were moved to PSRAM in 0.4.135; why so little was left there is not proven. One
cause was measured on a bench screen on 2026-12-29: connections that are closed and still hold their memory.

## The symptom

- GitHub 631, a Guition JC8048W550 (5 inch) on firmware 0.81.0: a restart every six to eight minutes, each an abort on a
  failed allocation. Five pages, a weather tile on Sky, a media player, a camera, images, one plugin.
- TR-2X5P26, a Waveshare 7 inch, 45 tiles on six pages, no plugins: "keeps rebooting after a couple of minutes".
- TR-W153F2, a Waveshare 4 inch (480 x 480) on firmware 0.82.0, five tiles on one page, the plugins voice_assist and
  waveshare4b_audio: one such restart on 2026-12-26. Its owner wrote for something else: it does not wake from its
  night standby ([waveshare4b-gone-after-the-night.md](waveshare4b-gone-after-the-night.md)).

## What we know

What the Waveshare kept of its three crashes (`heap_watch`; times are seconds after its boot):

| Crash (UTC) | Lowest | Failed requests | The last one | Free inside then |
|---|---|---|---|---|
| 2026-12-23 20:45 | 11,560 B at 1042 s | 1 | 4096 B at 1044 s | 15,888 B |
| 2026-12-24 00:04 | 8,348 B at 1222 s | 20 | 4096 B at 1223 s | 18,160 B |
| 2026-12-27 17:17 | 1,020 B at 418 s | 16,892 | 704 B at 503 s | 2,080 B |

- At rest the same screen has 36 to 38 KB free inside, its largest block 20 KB, its lowest 20.8 KB 275 s after a start
  (firmware 0.82.0, Wi-Fi at -68 dBm when the report was made, which says nothing of the moment of a crash).
- The first two crashes share one call chain, inside a draw. The weather chart asked 4096 bytes twice there when its line
  was wider than 512 pixels. That it was this chart is very likely and not proven: there was no ELF, and the report does
  not say how the weather tile was set.
- The third has another chain, not a draw. Its 16,892 failures by 503 s look like something that asks again and again.
- **TR-W153F2 is decoded.** 1280 bytes for the JSON of an answer to the app, asked by ESPHome's `api.respond`
  (`SerializationBuffer::reallocate_heap_`), 1492 s after its boot, with 4,188 B free, 1,984 B at the lowest and 250
  failed requests. Every message and every ping asked for it, 1280 bytes and then 2560 where the answer is longer.
  `app_answer.h` (2026-12-28) writes it to PSRAM first. By its hello (room 16,052, tiles 3,592, the
  reserve of 10 KB) this screen rests at about 22.7 KB. So a large layout is not needed to run out.
- 631's decoded chains end in the sky, the glow object and the list of picture questions. The issue holds no reading of
  the memory.

**A replay on a computer, 30 minutes (2026-12-28).** The host build of the 5 inch, a layout like 631's, every plain `new`
counted with its call stack: 176 page turns, 293 track changes, 209 pictures asked and served, no errors. The least in
use was 49.9 KB in the first ten minutes and 49.1 KB in the last ten; the peaks stayed at 59.6 to 60.0 KB. So no leak in
what was counted. Not counted: lwIP, Wi-Fi and any `malloc` in C. Not the same: a 3 x 3 grid for a 4 x 2, no plugin, the
sizes of a 64-bit computer.

**What the voice plugins hold on the Waveshare 4 inch** (read in ESPHome 2026.11.1 and in the plugins, not measured). The
wake word is on by default and listens in standby too. Inside the chip, all the time: the microphone's task (4096 bytes)
and its I2S buffers (four of 256 samples, 2 KB at one channel of 16 bits), the wake word's task (3072 bytes, because
`task_stack_in_psram` is not set), and the plain requests of its frontend and four models, which were not counted. So
some 9 KB at least. The models' arenas and the ring buffers take PSRAM first. While it speaks, the speaker's task (4096
bytes) and its I2S buffers come on top; waveshare4b_audio stops the microphone for that long. Waking the glass asks
nothing of the audio.

**The settings.** The S3 boards keep ESP-IDF's defaults for Wi-Fi and lwIP, inside the chip
(`packages/hardware/esp32s3-rgb.yaml`). An S3 build of 2026-12 reads: 32 dynamic send buffers, 10 static and 32 dynamic
receive buffers, a TCP send buffer and window of 5760 bytes each, a segment of 1440.

**A calculation, not a measurement.** At about 1.6 KB a full frame, 32 send buffers are some 51 KB, more than the 36 to
38 KB this screen has free. But one TCP connection keeps at most 5760 bytes unanswered, four frames: with lwIP's own copy
roughly 12 KB for one connection whose receiver stands still. It takes about three of those at once to empty this
screen, so one slow link alone does not explain it.

**Measured on 2026-12-29: connections the screen closed itself keep their memory.** The first two steps of the
experiment below, on a Guition 4 inch (S3), with API clients that stop reading, in two waves of three. ESPHome closes a
client that has not answered for 150 s. lwIP then still holds everything that client never acknowledged, for minutes,
and it keeps a block of 1536 bytes for each waiting message, however short (`TCP_OVERSIZE` is one segment).

| Same script, same screen | Free inside, over the run | Lowest | Closed connections still held |
|---|---|---|---|
| Without the repair | 82, 69, then 49 KB, and it stays there | 33.1 KB | 8 |
| With it (`closed_connections.cpp`, dropped 20 s after the last answer) | back to 85 KB | 43.5 KB | 0 |

The repair was tried on a CYD and a P4 too: closed connections went after 20 s, slow and healthy ones were left alone.
It is on dev since 2026-12-29, after 0.4.135. This shows one way the memory goes, in an imitated situation. That it
is what happened on the three screens above is not shown: none of their reports counts connections.

## Ruled out

- A leak in the firmware's own C++ on this path, as far as the replay above reaches.
- The sky as the 4096 bytes: at most 3216 bytes a strip in 0.4.125 to 0.4.134. The rounded corners: at most 2048 at the
  radius of these boards.
- **Two settings, tried on 2026-09-20 and taken back** (the comment in `esp32s3-rgb.yaml`). Moving Wi-Fi and lwIP to PSRAM
  (`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`) broke the picture. Four receive buffers with TCP windows of 2880 bytes made the
  API stall under a large layout, then hang. Neither is a fix to try again without a new reason.

## Candidates

1. The network, shown to be possible on 2026-12-29 (above): several connections whose receiver is slow or gone (Home Assistant, the app, a log reader, picture
   downloads), each holding its send buffer and Wi-Fi's copies. Every API client costs a 480 glass kilobytes too
   ([little-memory-inside-on-480-glass.md](little-memory-inside-on-480-glass.md)).
2. Receiving: up to 32 dynamic buffers when the loop is too busy to read.
3. A burst of temporary plain requests on top of a low rest: each message from the app is copied (up to 4096 bytes) and
   answered through a buffer of its own.
4. A plugin or a C library, which the replay did not count.

## The deciding experiment

A report shows the free memory, the lowest, the failed requests and the signal. Nothing found in it, or in Debug mode,
shows how many network buffers are in use, so that comes first:

1. A counter on a test build: Wi-Fi's buffers in use and lwIP's bytes unanswered per connection, logged with the free
   memory inside the chip each time that falls. ESP-IDF's `esp_wifi_statis_dump` writes Wi-Fi's buffers to the log; what
   it prints on these chips was not tried.
2. Hold the receivers back on purpose: one API client that stops reading, then two, then three, with the same layout.
3. Free memory that falls in step with the buffers in use points at candidate 1 or 2. Free memory that falls while they
   stay level rules those out.

Only after that a setting changes, one at a time, and it runs on an S3, a P4 and a CYD before it goes anywhere: the free
memory at rest, the lowest, and the API under a large layout, which is what broke in September.

## Pointers

`components/smart_display/heap_watch.cpp` (what a crash keeps), `packages/hardware/esp32s3-rgb.yaml` (the settings and
September's comment), `components/smart_display/weather_chart.h` and `roomy.h` (0.4.135's repair), GitHub 631.
