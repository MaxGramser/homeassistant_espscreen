# The energy history

The energy history answers what the live energy card cannot: what the house used yesterday, what the solar panels made
last week, what the washing machine took last month. It is a full screen with three tabs, Usage, Solar and Devices, and a
device's own screen, a day, a week, a month or a year at a time. It is a module of the full tier (docs/MODULES.md): a
board with 8 MB of flash or more has it, a board with 4 MB keeps the power graph a circle of the energy card opens.

It needs nothing of its own. Everything comes from the Energy settings in Home Assistant (Settings, Dashboards, Energy)
and from the statistics Home Assistant keeps for them, as its own Energy dashboard does.

## How you get there

- The energy card: the energy history is its card, as any tile's tap opens its card. A circle opens its own part of it:
  the house, the grid and the battery open Usage, the sun opens Solar, a device opens that device, Other and Untracked
  open Devices. A tap anywhere else on the card, and a hold, open Usage. The tile's tap set to Nothing in the editor
  opens nothing. A screen without the module keeps what it had: a circle opens its sensor's power graph.
- A tile of a device's energy or power sensor, when that sensor is a device in the Energy settings: the app marks such a
  tile (`eh`) for a screen whose hello says `energy_history`, and a tap opens the device instead of its graph.
- The tiles Used today and Solar today (below): a tap or a hold opens Usage or Solar, today.

## Tiles of today

Two of the screen's own cards, `screen.energy_today` (Used today) and `screen.solar_today` (Solar today), show the day's
number and today's hours: beside each other on a card two cells wide (as the editor starts them), the hours under the
number on any other. A past hour is its layers in Home Assistant's energy colours, an hour to come a short stub of the
empty history's grey, and Solar today shows Home Assistant's forecast for the hours to come, lighter. The editor offers
them only for a screen whose board has the module (boards.json `modules`), and they keep no face, second line or action
of their own. The app sends today's hours with the tile's state (`et`: the layers' colours `k`, the hours `s`, the day's
number `u`, the hour that holds now `now`, the forecast `f`; `energy_history.tile`), worked out as the history's day of
today, and again when they are five minutes old (`energy_due`): the recorder's hourly statistics come a few minutes after
each hour.

The screen opens on today. The keys at the bottom step to the period before or after (‹ ›) and pick a day, a week, a month
or a year; a tab keeps the period, as Home Assistant's dashboard keeps its date for every card. The words on the keys get
smaller where four do not fit, and on a narrow glass they are the first letters (D W M Y), as Apple Health shows them.

## What it shows

- **Usage**: what the house used in each hour (or day, or month), stacked from the bottom: what came from the sun, from
  the battery, from the grid, in Home Assistant's energy colours. The number is the period's use; the legend says what each
  source gave.
- **Solar**: what the sun made in each bucket: what the house used itself (or put in the battery) and what went to the
  grid. Today also shows Home Assistant's forecast for the hours still to come, lighter, behind them.
- **Devices**: the devices that used something in the period, biggest first, each with a bar as long as its share of the
  biggest. The legend says what all devices measured and what none of them did (Untracked). A long list turns pages with
  the keys beside it (⌃ 1/6 ⌄), never by scrolling. A device with devices inside it (Home Assistant's "included in")
  counts what it measures and says how many devices it holds; a tap opens them, and the back key comes back.
- **Storage**: what went out of the batteries in each bucket above the line and what went into them below it, as Home
  Assistant's usage graph draws a battery, with their charge as a line over the bars (the recorder's mean of the
  battery's charge sensor, weighted by capacity for more batteries, from 0 at the foot to 100 % at the top). Today the
  number is the charge now and the words beside the period say whether they charge or discharge; a dotted line runs from
  now to full (or empty) at the power of now, and the top line says when ("full at 16:45", with a usable capacity in the
  Energy settings). Every other period's number is what went out of them. The legend says what went in and what went out.
  On a big glass the panel shows the batteries as a shape filled as far as they are charged, what they hold of their
  capacity, where what went in came from (the sun, the grid) and where what went out went (the house, the grid) with
  their shares, what that covered of the house's use, the cycles (out over capacity), for a month or a year out over in,
  and each battery when there are more. The name leaves room for other storage later.
- **A device**: what it used in each bucket, in its colour of Home Assistant's chart palette (by its place in the Energy
  settings), with its average and its highest bucket.

**Tabs.** A tab stands only for what the house has, from Home Assistant's Energy settings (`tb` in every answer): Usage
always, Solar with a solar source, Storage with a battery, Devices with devices; nothing to set in the editor. The tabs
take as much room around their words as fits; where they do not fit, less room, then the small font, and where even that
does not fit (four tabs on a glass 320 wide, on the upright Sticky) each tab is its icon and the chosen one its word
beside it. The battery's circle on the energy card opens Storage.

A finger on the bars shows the bucket under it in the number's place (its hour, its day, its month), the others dimmed,
until it lifts, as the history card does.

## How the numbers are made

`screen_manager/app/energy_history.py` works them out as Home Assistant's frontend does (data/energy.ts):

- the period is a day, a week (from Monday), a month or a year, in Home Assistant's time zone; its statistics come per hour
  for a day, per day for a week and a month, per month for a year (`getSuggestedPeriod`);
- one `recorder/statistics_during_period` call holds every statistic the Energy settings name, with `types: ['change']`
  and `units: {'energy': 'kWh'}`;
- each bucket's grid, solar and battery statistics are summed and split by `computeConsumptionSingle`, ported step for
  step: the house's use is what came in less what went out, filled first from the sun, then the battery, then the grid
  (`inferConsumption`); a battery with a statistic for each direction (to the home, to the grid, from the grid, from the
  sun) keeps those flows as measured and only the rest is worked out;
- a whole-home meter (the "home" source) is the house's use in every bucket it has a reading for; what it counts that no
  source explains is a layer of its own, Home, in the screen's blue (the usage graph's `used_home`, which Home Assistant
  draws in its primary colour);
- the period's use is the buckets' use summed, as the usage graph's total, so an hour that sent out more than came in
  lowers the day;
- a device is its own change less the change of the devices inside it, never below 0; a device with devices inside it
  counts its whole change in the list and opens them;
- Untracked is the house's use (or a group's) less every device of the level, never below 0;
- an hour without a statistic is no 0: it has no bar; a row the recorder answers from the end of the period on (it
  sends the bucket that starts at `end_time` too) belongs to the next period and is left out;
- a device is named as Home Assistant's energy cards name it (`computeEnergyLabel`): the name in the Energy settings, else
  the name of the sensor's device (after the device above it, when it has one), with the sensor's own name added where
  two devices would share a label, else the sensor's name, the recorder's name for it, its id.

A week starts on Monday. Home Assistant starts it on the first weekday of each person's own profile, which the app cannot
see; a profile that starts the week on Sunday shows the week a day apart.

Numbers read as Home Assistant writes energy: two decimals below 10, one below 100, none above, in the screen's number
style.

## On the wire

The screen asks with the event `esphome.screen_energy`: `what` (usage, solar, devices, device, storage), `span` (day, week, month,
year), `back` (0 is the period that holds now), `id` (a device's or a group's statistic, or a device's power sensor from
the energy card's circles), `page` and `per` (the rows its card holds). The app answers only a screen whose hello says
`energy_history`, and for the house only a screen with an energy card or an energy tile; any other screen only for a device
whose sensor is a tile of its own. Answers are kept two minutes for the period that holds now and half an hour for an
older one, and screens asking at the same time share one fetch.

The screen keeps its last six answers, so a step back shows at once. One of more than two minutes old is asked again
(`fresh` in `energy_history.h`), as the card opens or steps to it and every ten seconds while it stays open; the kept one
shows until the new one is here, and one that came on another day not at all (`same_day`). An answer that comes while a
finger reads the bars is drawn once it lifts.

The answer is the op `energy` (`receive_answers.h`):

| key | what |
|---|---|
| `what`, `span`, `back`, `id` | what it answers |
| `t0`, `o`, `n`, `now` | the first bucket's start (unix time), Home Assistant's offset from UTC, the buckets, the one that holds now |
| `k`, `s`, `tot` | the layers' colours (solar, battery, grid, home, return, or c0 to c8 for a device), the bars per layer and bucket (null where there is no statistic), each layer's total (not `v`, which the page protocol keeps for itself) |
| `f` | the solar forecast per bucket, from now on |
| `u` | the period's number: the house's use, what the sun made, the device's |
| `d`, `t`, `x`, `max`, `pg`, `pages` | the devices' page: rows of statistic `e`, name `n`, kWh `v`, colour `c`, devices inside `in` and icon `i`; what they measure together, Untracked, the biggest, the page and the pages |
| `tb` | the tabs the house has: 1 Solar, 2 Storage, 4 Devices (Usage always) |
| `sc`, `sn`, `pw`, `tf`, `te` | Storage: the charge per bucket in percent, the charge now, the power now (W, + out and - in), when the batteries are full or empty at it (unix time) |
| `sp`, `cv`, `cap`, `cy`, `ef`, `bt` | Storage: from the sun, from the grid, to the house, to the grid (kWh); what went to the house as a percent of its use; the capacity (kWh); the cycles; out over in for a month or a year (percent); each battery `[name, charge, capacity]` when there are more |

A layer's key has eight letters at most: the screen reads no more (what went into a battery is `charge`).

The screen keeps the last six answers, so a step back and forth again shows at once, and asks once more after ten
seconds without an answer.

## On every glass

The card picks its arrangement from the room the glass gives it, never from a board (`energy_history::arrange`):

| The room | The arrangement |
|---|---|
| neither wide nor tall (a 4-inch square) | the number above the graph, its legend at the right, or under the number in columns when its lines do not fit beside it (four layers stand two by two) |
| wide and low (480 × 320, 800 × 480) | the number beside the graph, its legend under it, name over value |
| narrow and tall (320 × 480, 480 × 800 standing) | the number above the graph, its legend under it in as many columns as fit |
| a big glass lying down (160 mm and wider) | the graph with a panel beside it: the period's sources and the devices that used it; the panel is the legend (each source with its share, under a finger the bucket's), the number stands alone |
| a big glass standing up | the same panel under the graph |

A row of the devices gives up what does not fit, in this order: its icon, then the unit after its number (the header says
kWh). The legend does the same: where one of its lines does not fit its column with the unit, every value gives it up
(the number above says kWh), and a line that still does not fit ends in dots before the graph, never under it.

On paper a layer is a tone (docs/PAPER.md, "Ink"): the sun the light grey, the grid the darker one, the battery ink, so
a bar and its legend tell them apart (both colours would be the light grey). A home meter's own layer is the accent,
ink as well: a house with a battery and a home meter shows those two alike on paper.

The render harness audits every shot it takes (`tools/render/energy_history.py`, `layout_faults`): the card reports on
the host each word with the box its letters take, each card and key that shows, and each place to tap
(`tell_layout`), and a word over a word, a word half on a card, a part past the glass or two places to tap over each
other is a warning of the run. `--home-meter` gives the house a whole-home meter, so the usage has four layers. The hours under a day's bars are a quarter of a day apart where they fit, else half a day.

## Places a change touches

- `screen_manager/app/energy_history.py` and `tests/test_energy_history.py` for the numbers.
- `screen_manager/app/manager/energy.py` (`energy_loop`, `answer_energy`, `energy_data`, `energy_names`) for who may ask, and
  the `eh` mark of a tile in `manager/tile_message.py`.
- `components/smart_display/energy_history.h` and `tests/test_energy_history.cpp` for the words, the scale and the
  arrangement.
- `components/smart_display/module_energy_history.cpp` for how it is drawn and what a finger does.
- `receive_answers.h` (op `energy`), `receive_tile.h` (the tile's `eh`), `energy_view.cpp` (the circles), `tile_tap_lvgl.h` (a device's tile),
  `card_kinds_lvgl.h` (the card's row) and `packages/core.yaml` (the hello's `energy_history`).
- `screen.energy_history` in `screen_manager/translations/*.json` for its words, and `CHART_1` to `CHART_9` in `theme.h`
  for the devices' colours.
- For the tiles of today: `render_tile` in `module_energy_history.cpp`, `is_energy_today` in `runtime_model.h`, `et` in
  `receive_types.h`, `energy_today` and `energy_due` in `manager/energy.py` (and `page_service.py`), `catalogue/screen.yaml`
  (their memory), `core.BUILTIN` and `tile_icons.DIAGRAM_TILES`, and in the editor `ENERGY_TODAY_TILES`, `libraryBase`
  and `canonicalOptions` (`web/tests/energy-today.spec.ts`).
