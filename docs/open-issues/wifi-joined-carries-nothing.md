# Wi-Fi is joined and carries nothing, and why is not proven

Seen once, on 2026-12-29, on a Guition 4848S040 (ESP32-S3) at home, with dev's firmware of that afternoon. The screen
helps itself since 0.84.0 (`components/smart_display/link_guard.h`); what brings the link in that state is open.

## The symptom

Home Assistant lost the screen at 17:33:10 and did not get it back for 18 minutes, until a restart. All that time the
screen ran, said it was connected, and answered an API connection and `device_info` at once. The list of entities never
came, so Home Assistant gave up and tried again every half minute.

## What we know

- **Size decides.** Pings to the screen at 17:50: 56 bytes 12 of 12 (0.3 s on average, up to 1.2 s), 600 bytes 5 of 12,
  1400 bytes 0 of 12. Two other S3 screens, a P4, Home Assistant and the router lost none in the same seconds.
- **A restart cured it at once**: 36 of 36 in all three sizes, 25 seconds later, with a signal much like before.
- The signal had fallen in the hour before: -67, -71, -74, -80, -76 dBm; -71 after the restart.
- It began 34 seconds into an endurance test with three API clients that stop reading.
- Free memory inside was 33 to 61 KB in that state, with every test client gone, where this screen rests at 85 KB. That
  fits send buffers that Wi-Fi cannot get rid of; nobody counted them.

- **An imitation shows the same screen.** A bench build that loses every outgoing frame over 500 bytes, on a SenseCAP
  (ESP32-S3) at -25 dBm: connected, no list of entities, and free memory inside from 83 to 27 KB in a minute, as each
  new client leaves words behind. So the memory is what such a link does, not what makes it.

- **The guard, on that imitation** (firmware 0.84.0's, same day). A link that joining again cures: a SenseCAP (S3), a
  CYD and a Guition 4.3 (P4) came back by themselves with all their entities, no restart, the P4 within a minute. One that only a restart cures: three times joined again,
  then one restart, back after 4 minutes.
- **It may be older.** GitHub 414 (Waveshare ESP32-S3 4.3 inch, November): offline after one change and never back, at
  -50 dBm; its reporter solved it on a network with several access points with `post_connect_roaming: false` among other
  things. GitHub 598 (Waveshare S3 7 inch) loses Home Assistant every few minutes. Neither was measured.

## Ruled out

- **The endurance test alone.** The same test in full on the same screen after the restart: 77 rounds of pings of 56 and
  1400 bytes, none lost, and Home Assistant stayed.
- The whole network, the router or Home Assistant: the other screens had no loss.

## Candidates

1. A weak link to a far access point. ESPHome looks for a better one three times, 5 minutes apart, and then never again
   (`ROAMING_MAX_ATTEMPTS`), so a screen stays with one that got worse.
2. The Wi-Fi driver's send queue, stuck.

## The deciding experiment

The guard writes a warning with the pings answered, the signal and the free memory each time, and whether joining again
was enough or a restart was needed. Enough: candidate 1. Only the restart: candidate 2, and then `esp_wifi_statis_dump`
on that screen before it restarts.
