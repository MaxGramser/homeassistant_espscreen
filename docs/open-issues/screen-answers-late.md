# Screens that answer the app late

Open since 2026-12-16. The app's log often says that a screen "did not answer state in time; sent once more", and far more often
"Retrying screen sync (TimeoutError)". The second sending of the same packet nearly always gets its answer, and nobody has seen a
screen show something wrong because of it, but every one is a second or more in which a change waits.

## What we know

In the last 3000 lines of one home app's log (2026-12-16, a day the robot's map was on one screen for hours):

| Screen | "did not answer ... in time" |
|---|---|
| Guition 10.1 | 27 for `state`, 8 for `robot`, 1 for `saver` |
| Guition Wallbox | 11 for `state`, 1 each for `value` and `saver` |
| CYD 2.8 | 4 for `state` |
| Guition 4.3, SenseCAP | 2 and 1 for `ping`, 1 for `state` |

- In the same lines, 196 times "Retrying screen sync (TimeoutError)": far more than the resends above, so most come from another
  path (a ping, a saver, a hello), each followed by a sync a second later.
- The 10.1 drew the robot's map for most of that day. It is also the screen with the most to draw.
- Older than that day: the lines were there before the robot's live map.
- Twice the 10.1 did not even answer the request to disconnect within ten seconds.

## Ruled out

Nothing yet.

## Candidates

- The screen's loop is busy for more than the app's wait: drawing (the robot's map, a picture), a page being prepared.
- The Wi-Fi of the screen, or the API connection's own queue, holds the answer.
- The app's wait is too short for what a large screen does with a `state` message.

## The deciding experiment

Log, per screen, the time from sending to answer of each message (not only the ones that time out), for a day with the robot's map
on the glass and a day without. The spread says whether it is the drawing, the network or the wait.

## Pointers

`screen_manager/app/page_delivery.py` (`_packet`, the resend), `screen_manager/app/manager/delivery.py` (`sync_one`, "Retrying screen sync"),
`docs/PAGES.md`.
