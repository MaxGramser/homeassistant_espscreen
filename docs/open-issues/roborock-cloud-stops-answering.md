# A Roborock's cloud stops answering when it is asked too often

Open since 2026-12-15. The robot on its map (docs/VACUUM.md, "The robot on its map") needs its place. Home Assistant has one
question for it, `roborock.get_vacuum_current_position`, which fetches the whole map (`GET_MAP_V1`) over the maker's cloud, also
when the robot is on the local network for everything else.

## What we know (a Roborock S8, Home Assistant 2026.12.2, python-roborock 7.26.1)

| When | Questions | Without an answer |
|---|---|---|
| afternoon, a run of nine minutes, each 1.4 s | 255 | 1 |
| early evening, each 1.4 s beside the app's own | 184 | 15 |
| evening, at 5, 3, 2 and 1.2 s alike | 78 | 20 |
| late evening, in its dock, each 1.5 s | 15 | 9 |
| the same after the integration was loaded again | 15 | 10 |
| in between, one a minute | 6 | 0 |

- Late in the evening the pattern is three answers, then none for some 30 seconds, then three again.
- An answer takes 1.0 s. One that does not come takes Home Assistant its whole ten seconds.
- Asking again after two seconds without waiting made the gaps shorter and then everything stopped: do not do that.
- The library's maintainers know it as a silent limit and advise days of rest
  ([318](https://github.com/Python-roborock/python-roborock/issues/318)). Home Assistant keeps 30 seconds between two maps "if we do
  not receive rate limiting issues" (its `const.py`, `IMAGE_CACHE_INTERVAL`).

## Ruled out

- The connection: loading the integration again changed nothing. (There is a fault of that kind too, with another pattern:
  [1012](https://github.com/Python-roborock/python-roborock/issues/1012).)
- Several screens: only the app asks, one question for all of them. A bench that measured beside it was the second asker.

## What was done

The app asks each five seconds (`PACE`), only while somebody looks. The more it asked in the last day, the slower it asks: the
first `FREE` (720) at that pace, then a gap that grows to 30 seconds (`SLOWEST`) by `DAY` (1500) questions; it never stops for
the day. It is quiet for half an hour (`QUIET`) after three of the last five questions got no answer (`LOST`), and questions in
the first 90 seconds of a run do not count (`SETTLING`). Meanwhile the robot stands where Home Assistant's last picture has it.
All in `screen_manager/app/vacuum_live.py`.

## A first run with the budget (2026-12-16)

After some ten hours without questions, one run of eleven minutes with the map on an awake screen all the time and nothing else
asking (the app at 663db7a7, `PACE` 5 s). Home Assistant's log has no failed `get_vacuum_current_position` that morning, where the
evening before had more than 250, and the app never fell quiet ("is not asked where it is" is not in its log). The robot was laid on
its map from its answers. The run was ended early by hand, so the hour's limit of 150 was not reached: it is still to be seen whether a
full run, or a second one the same day, keeps every answer.

A second run the same morning, without the hour's and the day's limit (only the brake on two lost answers), ran 31 minutes with
the map in view: at one question in 5 s some 370 questions, and with the first run some 500 in under an hour. One got no answer, in
the first seconds of the run, where Roborock never answers; the brake never came on. So 150 an hour is far below what the cloud
takes at this pace. Home Assistant logs only the questions that fail, so the counts follow from the pace and the time looked.
Still open: the day's limit (the evening of 2026-12-15 went silent after over a thousand, at 1.4 s and with two askers), and
whether the pace or the sum decides.

## A day of runs (2026-12-16)

Nine runs between 09:36 and 18:09, each started as soon as the battery allowed, with the map on an awake screen throughout: some two
thousand questions, nearly all at one in 5 s. 21 got no answer while the robot drove, every one with "Something went wrong creating
the map", which Home Assistant says when its ten seconds are over. They are not spread over the day:

- At a run's start, in its first minute: four starts of nine lost one or two. Roborock makes its map then.
- As a run ends, up to two minutes before the state says the robot goes home: three ends of nine lost two each.
- In the middle of a run: one, and one burst of eight in three minutes right after the app was restarted while the robot drove.
  Why that burst came is not known.

So the morning's brake after some 600 questions, taken for the cloud's limit, was the end of a run. After every brake the next
questions were answered again. In a day of runs at 5 s the cloud never went silent; the evening of 2026-12-15 (1.4 s, two askers)
is still the only refusal seen. Two changes followed: no lost question counts in a run's first 90 seconds, and the brake needs
three lost of five instead of two, so that the two of a run's end are none. `FREE` and `DAY` stay as a margin, since no limit was
found.

In the evening, with the robot in its dock and the map opened now and then, four of a few questions got no answer as well, and the
brake came on. In the dock that costs nothing: the robot stands where the picture has it.

Not seen yet: a run that starts and ends under both changes.

## The deciding experiment

After at least a day without any questions: one run looked at all the time, with nothing else asking, and count the questions and the
lost ones. If 150 in an hour lose none, try a second run the same day. If they do, a slower pace (10 s) or the pictures alone.

## Pointers

`vacuum_live.py` (`may_ask`, `locate`, `follow`), `tests/test_vacuum_live.py` (`Followed`), `module_vacuum_floor.cpp` (`looks`).
