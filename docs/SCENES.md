# A light as its glow, the weather as its sky

Two displays of a tile (catalogue `displays`) where the card itself is what it shows. Both are a choice in the tile's
settings, Display; the default stays the standard tile. This document says what is drawn, how it moves and what to change
where.

| Display | Tile | What it is |
| --- | --- | --- |
| `glow`, "Filled with light" | a light | The card is filled with the lamp's light, in its colour, from the left as far as it is dimmed. The light falls off past its edge. |
| `sky`, "Sky" | weather | The card is the sky outside: the sun, clouds that drift, rain, snow, lightning, fog, and stars at night, with the temperature and the condition on it. |

## Which screens have them

The module `scene_tiles` (docs/MODULES.md), so a board with 8 MB of flash or more. Such a screen says `light_glow` and
`weather_sky` in its hello; the app sends any other the standard tile (`screen: {feature, else}` in
`catalogue/light.yaml` and `catalogue/weather.yaml`), and the editor does not offer them there. A glass of ink has
neither: nothing moves on it (docs/PAPER.md).

## The light

- **A finger across it dims it.** The light's edge is under the finger at once; one command goes out when it lifts, as for
  a tile's slider (`commit_slider`, docs/OPTIMISTIC.md). It starts after 1.4 mm, so a tap stays a tap: that switches the
  lamp, and a hold opens its card. The light stays where the finger left it and takes the next one at once: while
  nothing is heard of the lamp for a second its icon breathes and nothing else changes. A finger that goes up or down first is not dimming and is left to the screen.
- **A change from elsewhere moves to it** on a spring (`light_glow::Spring`), a new colour runs over the card from left to
  right, and the percentage is always the real one.
- **Words change colour where the light ends**, a letter in two if it must.
- A lamp that only switches is wholly light or not, without a percentage. An unavailable one is the plain card.

## The sky

Home Assistant has fifteen conditions, so its integrations fold a lot of weather into one word: a drizzle, a shower and
steady rain are all `rainy`, a flurry and a blizzard both `snowy`, a hurricane and a dust storm both `exceptional`. What
tells them apart are numbers, and each integration gives some of them. The app puts those in one set of units and sends
them with a `sky` tile as `air` (`screen_manager/app/weather_air.py`); `weather_mood.h` turns the word and the numbers
into a sky. A number an integration does not give is left out, and the word then says it alone.

| Key | What | Where it comes from |
| --- | --- | --- |
| `r` | rain, mm in this hour | `precipitation` of the hourly forecast |
| `c` | how much of the sky is covered, % | `cloud_coverage` |
| `w` | wind, m/s (a gust counts for three quarters) | `wind_speed`, `wind_gust_speed` |
| `b` | where the wind comes from, degrees | `wind_bearing` |
| `u` | UV index | `uv_index` |
| `t` | degrees Celsius | `temperature` |

| Sky | When |
| --- | --- |
| Sun with a few slow rays | `sunny` |
| A fierce sun, large, with turning rays | `sunny` with a UV index from 6 or from about 28 °C |
| Clouds, as many as there are | `partlycloudy`, `cloudy`, by the cloud cover |
| Drizzle: many fine drops that hang in the air | `rainy` under half a millimeter an hour |
| A shower, steady rain | `rainy`, denser and faster with the amount |
| The sun through a shower | `rainy` with less than 60 % of the sky covered |
| A cloudburst: long streaks, sheets of rain, splashes at the foot | `pouring`, or from about 8 mm an hour |
| Storm: rain or snow that leans with the wind, clouds that race | wind from about 10 m/s, whole at 21 |
| Lightning that forks and lights the clouds, dry or with rain | `lightning`, `lightning-rainy`, more often in hard rain |
| Hail that bounces off the foot | `hail` |
| Flurries, snow, a blizzard | `snowy`, by the amount and the wind |
| Rain and snow at once | `snowy-rainy` |
| Banks of fog that slide past each other | `fog` |
| Wind one can see | `windy`, `windy-variant` |
| A sky full of dust | `exceptional` |
| Stars that twinkle, one that falls now and then, and the moon in its real phase | night, as far as the clouds leave it open |

The wind's direction counts too: from the east everything goes to the left. One weather turns into the next in 1.2
seconds.

The evening goes as slowly as it does outside (`weather_mood::hour`). From 40 minutes before sunset the sky takes its
colour and the sun goes down, past the foot of the card; from 40 minutes after it, it is night, and in between the moon
comes up and the stars appear. The morning is the same the other way round. The sky looks at the clock each minute and takes
that whole minute to go on (`Scene::MINUTE`), so nothing jumps. Today's sunrise and sunset come from the app with the tile
(`rise`, `set`); without them they are seven and eight o'clock. The colours are `theme::scene::SKY`: by day, at dusk and at night, each fair, grey, with snow, in a
thunderstorm and full of dust; a sky is a mix of those.

The clouds are worked out once, as a strip that meets itself at its ends, and drawn at a quarter of the card's size (an
eighth on a large one), as is the sun; the glass's dither hides it. Drops, flakes, stars and the lightning are drawn over
it at full size.

A cloud is flat and torn, not a heap of round puffs. Broad masses say where the clouds are, and their shape is noise
pushed about by other noise (Inigo Quilez's domain warping), drawn out sideways as the wind does. A fine grain that
repeats wears their edges into wisps where they are thin (as the clouds of Horizon Zero Dawn are eroded). The light comes
from above: each spot looks a few steps towards the sun through the strip, so the tops are white and the bellies a
blue grey, and far clouds fade into the sky's colour. Rain falls calmly: a drop takes one to two seconds down a card.

A lightning is worked out when it strikes (`Scene::lightning`): a line whose halves step aside, and the halves of those, with
twigs that leave it and fade. It finds its way down faintly, flashes two or three times through the same air, and lights the
clouds along its way. Four in ten stay inside the cloud.

## Behind the screensaver's clock

The same sky is a face of the screensaver's clock, Weather (docs/SCREENSAVER.md): over the whole glass, a little darker for
the white digits, with the sun and the moon beside them (`Spec::MIDDLE`, `scene_tiles::saver`). It is the weather whose
temperature the clock shows. Without the clock (`SaverFace::alone`) nothing stands on it and it is not darker. A new minute or another weather goes on in the same sky.

## What it costs, and when it rests

Nothing runs while nothing moves: a lamp at its level has no clock at all. What a page off the glass, an
open card or the screensaver hides makes no frames. The sky waits while a finger drags and for a moment after a
page turns, and its clouds are ready before such a page is opened (`turned`). It draws
clouds, the sun and stars at most 12 times a second and what falls at most 30, and slows down with the governor's background work
(`pressure::BACKGROUND`). A picture that takes long to draw comes less often, and the
skies on a page step together, so all of them take at most half of the time. An ESP32-S3 works a sky
of more than 120000 pixels out two by two (`FINE`), as any board does a larger one. On a whole
glass the sky between the clouds' cells is worked out once for every two by two pixels (`Scene::backdrop`); the moon, the
stars and what falls stay sharp (`sharp`). With reduced motion both are one still picture (docs/MOTION.md).

The pixels go straight into LVGL's draw buffer (`straight_paint.h`), as a cover's window does. Under a sky over
the whole glass the page's ground and the screensaver's are not drawn (`unseen`). On an ESP32-P4 the sky
goes straight onto the glass, as a live tile's picture: a task on the other core paints it at half the size, the picture
engine enlarges it, and the clock, kept as a picture of its own, is mixed over it (`sky_glass.h`).

## Where it is

| File | What it does |
| --- | --- |
| `sky_glass.h` | The screensaver's sky past LVGL, on an ESP32-P4. |
| `light_glow.h` | The light's pixels and its motion. Pure: no LVGL, no entity. |
| `weather_sky.h` | The sky's pixels and its motion. Pure as well. |
| `weather_mood.h` | Which sky a condition and its numbers are. Pure as well. |
| `screen_manager/app/weather_air.py` | Those numbers, from what the integration gives. |
| `rgb565.h` | The colours of 16 bits, their dither and their mixing, shared with the covers and the robot's floor. |
| `straight_paint.h` | The way into LVGL's buffer, and round corners for what covers a whole card. |
| `module_scene_tiles.cpp` | The colours, the words, the clock and the finger. |

## Tests

- `tests/test_light_glow.cpp`, `tests/test_weather_sky.cpp`: the pixels and the mood on a PC.
- `tests/test_scene_tiles.py`: which boards have them, what an older or smaller screen is sent, and the numbers
  of a sky.
- `tools/render/run.py guition --only scenes`: every size and every weather, and a finger that taps, holds, drags and
  wipes up.
