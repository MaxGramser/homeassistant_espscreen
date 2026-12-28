"""The energy history card's numbers (docs/ENERGY_HISTORY.md), the way Home Assistant's Energy dashboard works them out.

A screen with the energy history (module `energy_history`, a board with 8 MB of flash or more) asks for one view of one
period (`esphome.screen_energy`), and the app answers with the bars and the totals the card draws:

- the period is a day, a week, a month or a year, `back` periods before the one that holds now, in Home Assistant's
  time zone; the week starts on Monday. Its statistics come per hour for a day, per day for a week and a month and per
  month for a year, as `getSuggestedPeriod` in Home Assistant's data/energy.ts picks them;
- one `recorder/statistics_during_period` call with `types: ['change']` and `units: {'energy': 'kWh'}` holds every
  statistic the Energy settings name, as the dashboard asks for them;
- per period the grid, solar and battery statistics are summed (`getSummedData`) and split into what the house used
  from the sun, the battery and the grid by `inferConsumption`, ported below step for step;
- a device is its own change less the change of the devices inside it (`included_in_stat`), never below 0
  (hui-energy-devices-graph-card.ts and energy-devices-detail-graph-data.ts). The list's first level holds the devices
  inside no other one, and a device with devices inside it opens them. What no device measures is "Untracked":
  the house's use less every device of the level, never below 0.

The screen formats every number and word itself (its language, its number style); the message carries numbers, the
period's start and the ids a tap asks for next. Nothing here talks to Home Assistant but `fetch` and `forecast`.
"""
from __future__ import annotations

import calendar
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone, tzinfo

# The event a screen asks with, and the word its hello says when its firmware draws the card (module energy_history).
EVENT = 'esphome.screen_energy'
FEATURE = 'energy_history'
# The screen cards that show today's use and today's solar with their hours (catalogue/screen.yaml); a layout with one
# of them, or with the live energy card, may ask for the whole house.
TILES = ('screen.energy_today', 'screen.solar_today')
SPANS = ('day', 'week', 'month', 'year')
VIEWS = ('usage', 'solar', 'devices', 'device', 'storage')
# The tabs a house has (`tb` in every answer): Usage always, Solar with a solar source, Storage with a battery,
# Devices with devices in the Energy settings. A tab for what the house has not is no tab (docs/ENERGY_HISTORY.md).
TAB_SOLAR, TAB_STORAGE, TAB_DEVICES = 1, 2, 4
# getBatteryCapacity (data/energy-battery.ts): a capacity sensor's unit to kWh.
CAPACITY_UNITS = {'Wh': 0.001, 'kWh': 1.0, 'MWh': 1000.0}
# getSuggestedPeriod: an hour for a day, a day for a week or a month, a month for a year.
PERIOD = {'day': 'hour', 'week': 'day', 'month': 'day', 'year': 'month'}
# How far back a screen may step: two years of days, as far as Home Assistant keeps long-term statistics by default
# and further than a person taps.
MAX_BACK = {'day': 730, 'week': 104, 'month': 24, 'year': 10}
# Rows a screen may ask for on one page of the devices list; its card has room for fewer.
MAX_PER_PAGE = 12
# A device's name on the wire, as the live energy card cuts it.
NAME_BYTES = 48
# How long an answer is kept for screens asking the same: the period that holds now changes, older ones hardly do.
CACHE_SECONDS = {True: 120, False: 1800}


# ---- The period

@dataclass
class Window:
    span: str
    back: int
    start: datetime  # local, aware
    end: datetime
    starts: list[int]  # unix time of each bucket's start
    offset: int  # the zone's offset from UTC at the start, in seconds
    now_index: int  # the bucket that holds now, -1 when the period lies wholly in the past

    @property
    def period(self) -> str:
        return PERIOD[self.span]


def _months_back(year: int, month: int, back: int) -> tuple[int, int]:
    index = year * 12 + (month - 1) - back
    return index // 12, index % 12 + 1


def window(span: str, back: int, now: datetime, tz: tzinfo) -> Window:
    """The period `back` periods before the one holding `now`, and the start of each of its buckets.

    Hours are counted in UTC from the local midnight, so a day with a clock change has 23 or 25 of them, as the
    recorder has; days and months start at a local midnight, as the recorder sums them in Home Assistant's zone."""
    local = now.astimezone(tz)
    midnight = local.replace(hour=0, minute=0, second=0, microsecond=0)
    if span == 'day':
        day = (midnight - timedelta(days=back)).date()
        start = datetime(day.year, day.month, day.day, tzinfo=tz)
        nxt = day + timedelta(days=1)
        end = datetime(nxt.year, nxt.month, nxt.day, tzinfo=tz)
        first = int(start.timestamp())
        starts = list(range(first, int(end.timestamp()), 3600))
    elif span == 'week':
        monday = (midnight - timedelta(days=local.weekday()) - timedelta(weeks=back)).date()
        days = [monday + timedelta(days=i) for i in range(8)]
        edges = [datetime(d.year, d.month, d.day, tzinfo=tz) for d in days]
        start, end = edges[0], edges[-1]
        starts = [int(e.timestamp()) for e in edges[:-1]]
    elif span == 'month':
        year, month = _months_back(local.year, local.month, back)
        length = calendar.monthrange(year, month)[1]
        edges = [datetime(year, month, d, tzinfo=tz) for d in range(1, length + 1)]
        ny, nm = _months_back(year, month, -1)
        start, end = edges[0], datetime(ny, nm, 1, tzinfo=tz)
        starts = [int(e.timestamp()) for e in edges]
    elif span == 'year':
        year = local.year - back
        edges = [datetime(year, m, 1, tzinfo=tz) for m in range(1, 13)]
        start, end = edges[0], datetime(year + 1, 1, 1, tzinfo=tz)
        starts = [int(e.timestamp()) for e in edges]
    else:
        raise ValueError(span)
    moment = int(now.timestamp())
    now_index = -1
    if starts[0] <= moment < int(end.timestamp()):
        now_index = max(i for i, s in enumerate(starts) if s <= moment)
    offset = int(start.utcoffset().total_seconds()) if start.utcoffset() else 0
    return Window(span, back, start, end, starts, offset, now_index)


# ---- The statistics the Energy settings name

@dataclass
class Device:
    stat: str
    name: str
    parent: str | None  # the device it is inside of, when that device is in the settings too
    order: int


@dataclass
class Battery:
    """What the Energy settings say of a battery besides its energy: its name, its charge sensor (stat_soc), its usable
    capacity (`capacity` in kWh, or a sensor, entity_capacity) and its power sensor (stat_rate: + out, - in)."""
    name: str = ''
    soc: str = ''
    capacity: float | None = None
    capacity_entity: str = ''
    rate: str = ''


# A battery's statistics per direction (Home Assistant 2026, BATTERY_FLOW_KEYS in data/energy.ts): measured flows.
FLOW_STATS = {'grid_to_battery': 'stat_energy_from_grid', 'solar_to_battery': 'stat_energy_from_solar',
              'battery_to_home': 'stat_energy_to_home', 'battery_to_grid': 'stat_energy_to_grid'}


@dataclass
class Sources:
    from_grid: list[str]
    to_grid: list[str]
    solar: list[str]
    from_battery: list[str]  # every battery's discharge (getBatteryEnergyStatIds)
    to_battery: list[str]    # and charge
    devices: list[Device]
    forecasts: list[str]  # the config entries of the solar forecasts
    home: list[str] = field(default_factory=list)  # a whole-home meter (the "home" source), at most one
    # A battery by direction: its measured flows, and the totals of the batteries that have none (getSummedDataPartial).
    flows: dict = field(default_factory=dict)
    from_battery_totals: list[str] = field(default_factory=list)
    to_battery_totals: list[str] = field(default_factory=list)
    batteries: list[Battery] = field(default_factory=list)

    @property
    def measured(self) -> bool:
        return bool(self.flows)

    def ids(self) -> list[str]:
        out = self.from_grid + self.to_grid + self.solar + self.from_battery + self.to_battery + self.home
        out += [stat for stats in self.flows.values() for stat in stats] + [d.stat for d in self.devices]
        return sorted(set(i for i in out if i))

    def source_ids(self) -> list[str]:
        """The statistics whose rows make a bucket of the house (getSummedData's timestamps): no device's."""
        return self.from_grid + self.to_grid + self.solar + self.from_battery + self.to_battery + self.home


def sources(prefs: dict) -> Sources:
    """The energy statistics of each kind in the Energy settings (energy/get_prefs).

    A grid is one connection with an import and an export statistic; before Home Assistant 2026.3 it held lists of
    them (`flow_from`, `flow_to`), which this reads too. A battery is a pair of totals or, since 2026, statistics per
    direction, which stay measured flows (computeConsumptionSingle). A whole-home meter (the "home" source) is the
    house's use where it has a reading."""
    out = Sources([], [], [], [], [], [], [])
    batteries = []
    for source in prefs.get('energy_sources') or []:
        kind = source.get('type')
        if kind == 'grid':
            for flow in source.get('flow_from') or []:
                out.from_grid.append(flow.get('stat_energy_from'))
            for flow in source.get('flow_to') or []:
                out.to_grid.append(flow.get('stat_energy_to'))
            out.from_grid.append(source.get('stat_energy_from'))
            out.to_grid.append(source.get('stat_energy_to'))
        elif kind == 'solar':
            out.solar.append(source.get('stat_energy_from'))
            out.forecasts += [e for e in source.get('config_entry_solar_forecast') or [] if isinstance(e, str)]
        elif kind == 'home':
            out.home = [source.get('stat_energy_to')]
        elif kind == 'battery':
            batteries.append(source)
            capacity = source.get('capacity')
            out.batteries.append(Battery(
                name=str(source.get('name') or '').strip(), soc=str(source.get('stat_soc') or ''),
                capacity=float(capacity) if isinstance(capacity, (int, float)) and capacity > 0 else None,
                capacity_entity=str(source.get('entity_capacity') or ''), rate=str(source.get('stat_rate') or '')))
            if any(source.get(stat) for stat in FLOW_STATS.values()):
                out.to_battery += [source.get('stat_energy_from_grid'), source.get('stat_energy_from_solar')]
                out.from_battery += [source.get('stat_energy_to_home'), source.get('stat_energy_to_grid')]
            else:
                out.to_battery.append(source.get('stat_energy_to'))
                out.from_battery.append(source.get('stat_energy_from'))
    if any(any(b.get(stat) for stat in FLOW_STATS.values()) for b in batteries):
        out.flows = {key: [b.get(stat) for b in batteries if isinstance(b.get(stat), str) and b.get(stat)]
                     for key, stat in FLOW_STATS.items()}
        plain = [b for b in batteries if not any(b.get(stat) for stat in FLOW_STATS.values())]
        out.to_battery_totals = [b['stat_energy_to'] for b in plain if isinstance(b.get('stat_energy_to'), str)]
        out.from_battery_totals = [b['stat_energy_from'] for b in plain if isinstance(b.get('stat_energy_from'), str)]
    for kind in ('from_grid', 'to_grid', 'solar', 'from_battery', 'to_battery', 'home'):
        setattr(out, kind, [s for s in getattr(out, kind) if isinstance(s, str) and s])
    listed = [d for d in prefs.get('device_consumption') or [] if isinstance(d.get('stat_consumption'), str)]
    stats = {d['stat_consumption'] for d in listed}
    for order, d in enumerate(listed):
        parent = d.get('included_in_stat')
        out.devices.append(Device(d['stat_consumption'], (d.get('name') or '').strip(), parent if parent in stats else None, order))
    return out


def tabs(src: Sources) -> int:
    """The tabs the house has beside Usage (TAB_SOLAR, TAB_STORAGE, TAB_DEVICES)."""
    return (TAB_SOLAR if src.solar else 0) | (TAB_STORAGE if src.from_battery or src.to_battery else 0) | \
        (TAB_DEVICES if src.devices else 0)


def _number(state: dict | None) -> float | None:
    try:
        value = float((state or {}).get('state'))
    except (TypeError, ValueError):
        return None
    return value if value == value else None


def capacity(battery: Battery, states: dict) -> float | None:
    """getBatteryCapacity (data/energy-battery.ts): the capacity sensor's value in kWh where there is one, else the
    number in the settings; None when neither is a positive number."""
    value = battery.capacity
    if battery.capacity_entity:
        state = states.get(battery.capacity_entity)
        unit = ((state or {}).get('attributes') or {}).get('unit_of_measurement')
        number = _number(state)
        value = number * CAPACITY_UNITS[unit] if number is not None and unit in CAPACITY_UNITS else None
    return value if value is not None and value > 0 else None


def weighted(charges: list[tuple[float, float | None]]) -> float | None:
    """Several batteries' charge as one, as the energy distribution card weighs them: by capacity, a battery without
    one counted as the mean of those that have one, and with none at all a plain mean."""
    charges = [(soc, cap) for soc, cap in charges if soc is not None]
    if not charges:
        return None
    known = [cap for _, cap in charges if cap]
    mean = sum(known) / len(known) if known else 1.0
    weights = [(soc, cap if cap else mean) for soc, cap in charges]
    return sum(soc * cap for soc, cap in weights) / sum(cap for _, cap in weights)


def charge_now(src: Sources, states: dict, power_w=None) -> dict:
    """The batteries now: their charge as one (`soc`), the power (`power`, W, + out and - in, the sum of their stat_rate),
    their capacity together (`capacity`, kWh, only when every battery has one) and each battery's own (`each`).
    `power_w` reads a power sensor in W (energy_flow.power_w)."""
    each, total_power, any_power = [], 0.0, False
    for b in src.batteries:
        soc = _number(states.get(b.soc)) if b.soc else None
        cap = capacity(b, states)
        each.append((b.name, soc, cap))
        if b.rate and power_w:
            watts = power_w(states.get(b.rate))
            if watts is not None:
                total_power += watts
                any_power = True
    caps = [cap for _, _, cap in each]
    return {'soc': weighted([(soc, cap) for _, soc, cap in each]), 'power': total_power if any_power else None,
            'capacity': sum(caps) if caps and all(caps) else None, 'each': each}


async def fetch_charge(ha, src: Sources, w: Window) -> dict[str, list[float | None]]:
    """The batteries' charge per bucket of a day, a week or a month: the recorder's mean of each stat_soc (a sensor
    with a state class keeps one an hour), None where it has no row. A year has no line."""
    ids = [b.soc for b in src.batteries if b.soc]
    if not ids or w.span == 'year':
        return {}
    result = await ha.request('recorder/statistics_during_period', start_time=w.start.isoformat(),
                              end_time=w.end.isoformat(), statistic_ids=ids, period=w.period, types=['mean'])
    return means(result, w)


def means(result, w: Window) -> dict[str, list[float | None]]:
    """The recorder's rows ({statistic: [{start, mean}]}) by bucket of the window."""
    where = {start: i for i, start in enumerate(w.starts)}
    out = {}
    for stat, rows in (result or {}).items() if isinstance(result, dict) else []:
        values: list[float | None] = [None] * len(w.starts)
        for row in rows if isinstance(rows, list) else []:
            start = row.get('start') if isinstance(row, dict) else None
            mean = row.get('mean') if isinstance(row, dict) else None
            if not isinstance(start, (int, float)) or not isinstance(mean, (int, float)):
                continue
            if start > 1e11:
                start /= 1000
            index = where.get(int(round(start)))
            if index is not None:
                values[index] = float(mean)
        out[stat] = values
    return out


async def fetch(ha, ids: list[str], w: Window) -> dict[str, list[float | None]]:
    """The change of each statistic in each bucket of the window, in kWh; None where the recorder has no row."""
    if not ids:
        return {}
    result = await ha.request('recorder/statistics_during_period', start_time=w.start.isoformat(),
                              end_time=w.end.isoformat(), statistic_ids=ids, period=w.period,
                              types=['change'], units={'energy': 'kWh'})
    return changes(result, w)


def changes(result, w: Window) -> dict[str, list[float | None]]:
    """The recorder's rows ({statistic: [{start, change}]}) by bucket of the window."""
    where = {start: i for i, start in enumerate(w.starts)}
    out = {}
    for stat, rows in (result or {}).items() if isinstance(result, dict) else []:
        values: list[float | None] = [None] * len(w.starts)
        for row in rows if isinstance(rows, list) else []:
            start = row.get('start') if isinstance(row, dict) else None
            change = row.get('change') if isinstance(row, dict) else None
            if not isinstance(start, (int, float)) or not isinstance(change, (int, float)):
                continue
            if start > 1e11:  # milliseconds since Home Assistant 2023.9
                start /= 1000
            index = where.get(int(round(start)))
            if index is not None:
                values[index] = (values[index] or 0.0) + float(change)
        out[stat] = values
    return out


async def forecast(ha, entries: list[str], w: Window) -> list[float] | None:
    """The solar forecast in kWh per bucket from the hour that holds now on (energy/solar_forecast, Wh an hour), or
    None for a period without now in it or a house without a forecast."""
    if not entries or w.now_index < 0:
        return None
    result = await ha.request('energy/solar_forecast')
    return forecast_buckets(result, entries, w)


def forecast_buckets(result, entries: list[str], w: Window) -> list[float] | None:
    out = [0.0] * len(w.starts)
    found = False
    ends = w.starts[1:] + [int(w.end.timestamp())]
    for entry in entries:
        hours = ((result or {}).get(entry) or {}).get('wh_hours') or {}
        for moment, wh in hours.items():
            try:
                at = datetime.fromisoformat(str(moment).replace('Z', '+00:00')).timestamp()
                value = float(wh) / 1000
            except (TypeError, ValueError):
                continue
            for i, (begin, finish) in enumerate(zip(w.starts, ends)):
                if begin <= at < finish and i >= w.now_index:
                    out[i] += value
                    found = True
                    break
    return out if found else None


# ---- What the house used, per bucket (data/energy.ts)

def infer_consumption(from_grid: float, to_grid: float, solar: float, from_battery: float, to_battery: float,
                      used_total: float | None = None) -> dict:
    """inferConsumption: one bucket's energy split into flows, in Home Assistant's order of priority (solar to the
    battery, solar to the grid, the battery to the grid, the grid to the battery, then the house from solar, the
    battery and the grid). The excess of the grid over the house charges the battery first."""
    to_grid, to_battery = max(to_grid, 0.0), max(to_battery, 0.0)
    solar, from_grid, from_battery = max(solar, 0.0), max(from_grid, 0.0), max(from_battery, 0.0)
    if used_total is None:
        used_total = from_grid + solar + from_battery - to_grid - to_battery
    remaining = max(used_total, 0.0)
    excess = max(0.0, min(to_battery, from_grid - remaining))
    grid_to_battery = excess
    to_battery -= excess
    from_grid -= excess
    solar_to_battery = min(solar, to_battery)
    to_battery -= solar_to_battery
    solar -= solar_to_battery
    solar_to_grid = min(solar, to_grid)
    to_grid -= solar_to_grid
    solar -= solar_to_grid
    battery_to_grid = min(from_battery, to_grid)
    from_battery -= battery_to_grid
    second = min(from_grid, to_battery)
    grid_to_battery += second
    from_grid -= second
    used_solar = min(remaining, solar)
    remaining -= used_solar
    used_battery = min(from_battery, remaining)
    remaining -= used_battery
    used_grid = min(remaining, from_grid)
    return {'used_solar': used_solar, 'used_grid': used_grid, 'used_battery': used_battery, 'used_total': used_total,
            'grid_to_battery': grid_to_battery, 'battery_to_grid': battery_to_grid,
            'solar_to_battery': solar_to_battery, 'solar_to_grid': solar_to_grid}


def consumption_single(from_grid, to_grid, solar, from_battery, to_battery, measured: dict | None = None) -> dict:
    """computeConsumptionSingle: with a battery's measured flows, those are kept and only the rest is estimated. A value
    of None is a kind the house has no statistic of (undefined in Home Assistant's code)."""
    if measured is None:
        return infer_consumption(from_grid or 0.0, to_grid or 0.0, solar or 0.0, from_battery or 0.0, to_battery or 0.0)
    clamp = lambda value: max(value or 0.0, 0.0)
    grid_to_battery, solar_to_battery = clamp(measured.get('grid_to_battery')), clamp(measured.get('solar_to_battery'))
    battery_to_home, battery_to_grid = clamp(measured.get('battery_to_home')), clamp(measured.get('battery_to_grid'))
    f_grid, t_grid, sun = clamp(from_grid), clamp(to_grid), clamp(solar)
    # A flow without a configured meter never passed one, so it stays out of the house's use.
    metered = lambda meter, flow: 0.0 if meter is None else flow
    t_battery = clamp(to_battery) + metered(from_grid, grid_to_battery) + metered(solar, solar_to_battery)
    f_battery = clamp(from_battery) + battery_to_home + metered(to_grid, battery_to_grid)
    used_total = f_grid + sun + f_battery - t_grid - t_battery
    inferred = infer_consumption(max(f_grid - grid_to_battery, 0.0), max(t_grid - battery_to_grid, 0.0),
                                 max(sun - solar_to_battery, 0.0), from_battery or 0.0, to_battery or 0.0,
                                 used_total=max(used_total - battery_to_home, 0.0))
    return {**inferred, 'grid_to_battery': inferred['grid_to_battery'] + grid_to_battery,
            'solar_to_battery': inferred['solar_to_battery'] + solar_to_battery,
            'battery_to_grid': inferred['battery_to_grid'] + battery_to_grid,
            'used_battery': inferred['used_battery'] + battery_to_home, 'used_total': used_total}


def _summed(data: dict, ids: list[str], n: int) -> list[float]:
    out = [0.0] * n
    for stat in ids:
        for i, value in enumerate(data.get(stat) or []):
            if value is not None:
                out[i] += value
    return out


def flows(src: Sources, data: dict, n: int) -> list[dict]:
    """computeConsumptionDataPartial for every bucket: each kind summed (getSummedData), a kind the house has no
    statistic of None, a battery by direction measured, and the house's use the home meter's where it has a reading."""
    def kind(ids):
        return _summed(data, ids, n) if ids else None
    grid_in, grid_out, sun, home = kind(src.from_grid), kind(src.to_grid), kind(src.solar), kind(src.home)
    battery_in = kind(src.to_battery_totals if src.measured else src.to_battery)
    battery_out = kind(src.from_battery_totals if src.measured else src.from_battery)
    if src.measured:
        battery_in = battery_in or [0.0] * n
        battery_out = battery_out or [0.0] * n
    measured = {key: _summed(data, ids, n) for key, ids in src.flows.items()} if src.measured else None
    home_known = _known(data, src.home, n) if src.home else [False] * n
    at = lambda series, i: None if series is None else series[i]
    out = []
    for i in range(n):
        f = consumption_single(at(grid_in, i), at(grid_out, i), at(sun, i), at(battery_out, i), at(battery_in, i),
                               {k: v[i] for k, v in measured.items()} if measured is not None else None)
        if home_known[i]:
            f['used_total'] = max(home[i], 0.0)
        out.append(f)
    return out


def own_use(src: Sources, data: dict, n: int) -> dict[str, list[float]]:
    """Each device's change per bucket less the change of the devices inside it, never below 0."""
    raw = {d.stat: [v or 0.0 for v in data.get(d.stat) or [None] * n] for d in src.devices}
    out = {}
    for d in src.devices:
        inside = [c.stat for c in src.devices if c.parent == d.stat]
        out[d.stat] = [max(raw[d.stat][i] - sum(raw[c][i] for c in inside), 0.0) for i in range(n)]
    return out


def _round(value: float) -> float:
    """kWh on the wire: three decimals below 10, as Home Assistant's tooltips show small values, fewer above."""
    if value <= 0:
        return 0.0
    return round(value, 3 if value < 10 else 2 if value < 1000 else 0)


def _known(data: dict, ids: list[str], n: int) -> list[bool]:
    """Whether the recorder has a row for a bucket in any of these statistics: a bucket without one is not 0."""
    return [any((data.get(stat) or [None] * n)[i] is not None for stat in ids) for i in range(n)]


# ---- The message

def message(view: str, w: Window, src: Sources, data: dict, glyph=None, icons: dict | None = None,
            device: str = '', group: str = '', page: int = 0, per: int = 4, fc: list[float] | None = None,
            charge: dict | None = None, now: dict | None = None) -> dict:
    """What the card draws (op `energy`, page_receiver.cpp): the period (`span`, `back`, `t0`, `o`, `n`, `now`), the
    bars from the bottom up (`s`, a list of series in the order of `k`, the colours' keys), the totals of `k` (`tot`; the
    page protocol keeps `v` for itself), the house's use (`u`) and for the devices view a page of rows (`d`) with the page
    (`pg`, `pages`)."""
    period = Period(w, src, data, icons or {}, glyph)
    out = {'op': 'energy', 'what': view, 'span': w.span, 'back': w.back, 't0': w.starts[0], 'o': w.offset, 'n': period.n,
           'now': w.now_index, 'tb': tabs(src), 'u': _round(period.used)}
    if view == 'usage':
        return {**out, **period.usage()}
    if view == 'solar':
        return {**out, **period.solar(fc)}
    if view == 'storage':
        return {**out, **period.storage(charge or {}, now or {})}
    if view == 'device':
        return {**out, **period.device(device)}
    if view == 'devices':
        return {**out, **period.devices(group, page, per)}
    raise ValueError(view)


class Period:
    """One period of the house's energy, each view of it as the part of the message it fills."""

    def __init__(self, w: Window, src: Sources, data: dict, icons: dict, glyph=None):
        self.w, self.src, self.data, self.icons, self.glyph = w, src, data, icons, glyph
        self.n = len(w.starts)
        self.known = _known(data, src.source_ids(), self.n)
        self.split = flows(src, data, self.n)
        # The house's use: used_total summed over the buckets with a reading, as the usage graph's total (unclamped).
        self.used = max(sum(f['used_total'] for f, known in zip(self.split, self.known) if known), 0.0)

    @staticmethod
    def bars(series, known: list[bool]) -> list:
        """A series as it is drawn: a bucket without a reading is no bar, not a bar of 0."""
        return [_round(value) if there else None for value, there in zip(series, known)]

    def flow(self, field: str) -> list[float]:
        return [f.get(field, 0.0) for f in self.split]

    def usage(self) -> dict:
        shown = []
        if self.src.solar:
            shown.append(('solar', self.flow('used_solar')))
        if self.src.from_battery or self.src.to_battery:
            shown.append(('battery', self.flow('used_battery')))
        shown.append(('grid', self.flow('used_grid')))
        if self.src.home:
            # What the home meter counts that no source explains (the usage graph's used_home, Home Assistant's primary colour).
            shown.append(('home', [max(0.0, f['used_total'] - f['used_grid'] - f['used_solar'] - f['used_battery']) for f in self.split]))
        return {'k': [key for key, _ in shown], 's': [self.bars(series, self.known) for _, series in shown],
                'tot': [_round(sum(series)) for _, series in shown]}

    def solar(self, forecast: list[float] | None) -> dict:
        made, exported = _summed(self.data, self.src.solar, self.n), self.flow('solar_to_grid')
        mine = [max(all_of_it - gone, 0.0) for all_of_it, gone in zip(made, exported)]
        known = _known(self.data, self.src.solar, self.n)
        out = {'k': ['solar', 'return'], 's': [self.bars(mine, known), self.bars(exported, known)],
               'tot': [_round(sum(mine)), _round(sum(exported))], 'u': _round(sum(made))}
        if forecast:
            out['f'] = [_round(value) for value in forecast]
        return out

    # ----- The devices

    def device(self, stat: str) -> dict:
        own = own_use(self.src, self.data, self.n).get(stat)
        if own is None:
            return {'error': 'unknown'}
        dev = next(d for d in self.src.devices if d.stat == stat)
        total = _round(sum(own))
        return {'id': stat, 'k': ['c%d' % (dev.order % 9)], 's': [self.bars(own, _known(self.data, [stat], self.n))],
                'tot': [total], 'u': total, 'name': _name(dev, self.icons)[:NAME_BYTES]}

    def whole(self, stat: str) -> float:
        """All a device measures, the devices inside it included."""
        return sum(value or 0.0 for value in self.data.get(stat) or [])

    def devices(self, group: str, page: int, per: int) -> dict:
        """The devices by what they used, a page of them; with `group` those inside that device, and what it measures
        that none of them does (`x`)."""
        out, base = {}, self.used
        if group:
            parent = next((d for d in self.src.devices if d.stat == group), None)
            if parent is None:
                return {'error': 'unknown'}
            base = self.whole(group)
            out = {'id': group, 'name': _name(parent, self.icons)[:NAME_BYTES], 'u': _round(base)}
        used = self.device_totals(group or None)
        tracked = sum(value for _, value in used)
        per = max(1, min(int(per), MAX_PER_PAGE))
        pages = max(1, -(-len(used) // per))
        page = max(0, min(int(page), pages - 1))
        return {**out, 't': _round(tracked), 'x': _round(max(base - tracked, 0.0)), 'max': _round(used[0][1]) if used else 0.0,
                'pg': page, 'pages': pages, 'per': per, 'd': [self.row(d, value) for d, value in used[page * per:(page + 1) * per]]}

    def device_totals(self, parent: str | None) -> list[tuple[Device, float]]:
        """The devices of one level, the most first. A device's place is all it measures, the devices inside it included:
        it opens them. One that used nothing in the period takes no row: a long list then holds what counts."""
        own = own_use(self.src, self.data, self.n)
        holders = {d.parent for d in self.src.devices}
        totals = [(d, max(self.whole(d.stat) if d.stat in holders else sum(own[d.stat]), 0.0))
                  for d in self.src.devices if d.parent == parent]
        return sorted((each for each in totals if each[1] >= 0.0005), key=lambda each: (-each[1], each[0].order))

    def row(self, d: Device, value: float) -> dict:
        row = {'e': d.stat, 'n': _name(d, self.icons)[:NAME_BYTES], 'v': _round(value), 'c': d.order % 9}
        if inside := len(_all_inside(self.src, d.stat)):
            row['in'] = inside
        icon = self.icons.get(d.stat, {}).get('icon')
        if code := self.glyph(icon) if self.glyph and icon else None:
            row['i'] = code
        return row

    # ----- The batteries

    def storage(self, charge: dict, now: dict) -> dict:
        """The Storage tab (docs/ENERGY_HISTORY.md, "Storage"): what went out of the batteries above the line (`battery`)
        and what went in below it (`charge`; a screen reads a key of eight letters at most), as Home Assistant's usage
        graph draws them, with where it came from and went (`sp`: from the sun, from the grid, to the house, to the grid,
        computeConsumptionSingle); the period's out (`u`), `cap` the capacity, `cy` the cycles (out over capacity), `cv`
        what went to the house as a part of the house's use, `ef` out over in for a month or a year, `bt` each battery when
        there are more."""
        ins, outs = _summed(self.data, self.src.to_battery, self.n), _summed(self.data, self.src.from_battery, self.n)
        went_in, went_out = sum(ins), sum(outs)
        to_home = sum(self.flow('used_battery'))
        out = {'k': ['battery', 'charge'], 's': [self.bars(outs, self.known), self.bars(ins, self.known)],
               'tot': [_round(went_out), _round(went_in)], 'u': _round(went_out),
               'sp': [_round(sum(self.flow('solar_to_battery'))), _round(sum(self.flow('grid_to_battery'))), _round(to_home),
                      _round(sum(self.flow('battery_to_grid')))]}
        used = sum(f['used_total'] for f, known in zip(self.split, self.known) if known)
        if used > 0:
            out['cv'] = int(round(min(max(to_home / used, 0.0), 1.0) * 100))
        if cap := now.get('capacity'):
            out['cap'], out['cy'] = _round(cap), _round(went_out / cap)
        if self.w.span in ('month', 'year') and went_in > 0:
            out['ef'] = int(round(went_out / went_in * 100))
        if len(self.src.batteries) > 1:
            out['bt'] = [[(name or '')[:NAME_BYTES], None if soc is None else round(soc), None if c is None else _round(c)]
                         for name, soc, c in now.get('each') or []]
        return {**out, **self.charge_line(charge, now), **self.charge_now(now)}

    def charge_line(self, charge: dict, now: dict) -> dict:
        """The charge per bucket (`sc`, the recorder's mean, weighted by capacity); a year has none."""
        if not charge or self.w.span == 'year':
            return {}
        capacities = {b.soc: capacity for b, (_, _, capacity) in zip(self.src.batteries, now.get('each') or [])}
        line = [weighted([((charge.get(b.soc) or [None] * self.n)[i], capacities.get(b.soc)) for b in self.src.batteries if b.soc])
                for i in range(self.n)]
        return {'sc': [None if value is None else round(value, 1) for value in line]} if any(v is not None for v in line) else {}

    def charge_now(self, now: dict) -> dict:
        """For the period that holds now: the charge (`sn`), the power (`pw`, W, + out) and when the batteries are full or
        empty at that power (`tf`, `te`, unix time; `now['at']` is now), a day's word beside its percent."""
        if self.w.now_index < 0:
            return {}
        out, soc, power = {}, now.get('soc'), now.get('power')
        if soc is not None:
            out['sn'] = round(soc, 1)
        if power is None:
            return out
        out['pw'] = round(power)
        cap, at = now.get('capacity'), now.get('at')
        if self.w.span == 'day' and cap and soc is not None and abs(power) >= 10 and at:
            left = 100.0 - soc if power < 0 else soc
            out['tf' if power < 0 else 'te'] = int(at + left / 100.0 * cap / (abs(power) / 1000.0) * 3600)
        return out


def _all_inside(src: Sources, stat: str) -> list[str]:
    """Every device inside this one, however deep."""
    out, todo = [], [stat]
    while todo:
        parent = todo.pop()
        for d in src.devices:
            if d.parent == parent and d.stat not in out:
                out.append(d.stat)
                todo.append(d.stat)
    return out


def _name(d: Device, icons: dict | None) -> str:
    """The label `names` worked out (computeEnergyLabel), else the name in the Energy settings, else the statistic."""
    return ((icons or {}).get(d.stat) or {}).get('name') or d.name or d.stat


def _device_name(device: dict | None) -> str:
    """computeDeviceName: the user's name for the device, else its own."""
    return str((device or {}).get('name_by_user') or (device or {}).get('name') or '').strip()


def _named_after_device(stat: str, registry: dict, devices: dict, entity: bool = False) -> str:
    """formatEntityName(entity, [parent_device, device(, entity)]) as the energy cards ask it: the names of the
    sensor's device and of the device it belongs to (parent_device_id), and with `entity` the sensor's own name."""
    entry = registry.get(stat) or {}
    device = devices.get(entry.get('device_id')) or {}
    parent = devices.get(device.get('parent_device_id')) or {}
    parts = [_device_name(parent), _device_name(device)]
    if entity:
        own = entry.get('name') if entry.get('name') is not None else entry.get('original_name')
        parts.append(str(own or ''))
    return ' '.join(part for part in parts if part)


def labels(entries, states: dict, registry: dict | None = None, devices: dict | None = None,
           metadata: dict | None = None) -> dict[str, str]:
    """computeEnergyDeviceLabels (data/energy.ts) for `entries`, (statistic, name in the Energy settings) pairs: the
    name in the settings; else, for a sensor Home Assistant has, the name of its device (and of the device above it),
    with the sensor's own name added where two devices would share a label (computeAmbiguousEnergyDevices); else the
    statistic's label: the sensor's name, the recorder's name, its id. Home Assistant asks it of the energy sensors
    (stat_consumption) for the history's cards and of the power sensors (stat_rate) for its live view.
    `registry` is the entity registry by entity id, `devices` the device registry by id, `metadata` the recorder's
    statistics metadata by statistic id."""
    registry, devices, metadata = registry or {}, devices or {}, metadata or {}
    entries = [(stat, name or '') for stat, name in entries if stat]
    by_label: dict[str, list[str]] = {}
    custom = set()
    for stat, name in entries:
        label = name or (_named_after_device(stat, registry, devices) if stat in states else '')
        if not label:
            continue
        if name:
            custom.add(stat)
        by_label.setdefault(label, []).append(stat)
    ambiguous = set()
    for stats in by_label.values():
        if len(stats) > 1:
            unnamed = [stat for stat in stats if stat not in custom]
            entity_labels = {_named_after_device(stat, registry, devices, entity=True) for stat in unnamed}
            if len(unnamed) < len(stats) or len(entity_labels) > 1:
                ambiguous.update(unnamed)
    out = {}
    for stat, name in entries:
        known = stat in states
        attrs = (states.get(stat) or {}).get('attributes') or {}
        label = name
        if not label and known:
            label = _named_after_device(stat, registry, devices, entity=stat in ambiguous)
        if not label:
            label = (attrs.get('friendly_name') if known else '') or (metadata.get(stat) or {}).get('name') or stat
        out[stat] = label
    return out


def names(src: Sources, states: dict, registry: dict | None = None, devices: dict | None = None,
          metadata: dict | None = None) -> dict:
    """Each device's label (labels, by its energy sensor) and icon, for the rows and titles of the history."""
    named = labels([(d.stat, d.name) for d in src.devices], states, registry, devices, metadata)
    return {d.stat: {'name': named[d.stat],
                     'icon': ((states.get(d.stat) or {}).get('attributes') or {}).get('icon') or 'mdi:flash'}
            for d in src.devices}


def unnamed_statistics(src: Sources, states: dict) -> list[str]:
    """The devices whose label only the recorder's metadata can give: no name in the settings and no sensor."""
    return [d.stat for d in src.devices if not d.name and d.stat not in states]


# A tile of today (Used today, Solar today) is worked out again when it is this old: the recorder's hourly statistics
# come a few minutes after each hour, as Home Assistant's own dashboard counts on (it refreshes at twenty past).
TILE_SECONDS = 300


def tile(m: dict) -> dict:
    """What a tile of today draws (`et`): its layers' colours (`k`), today's hours from the bottom up (`s`, null for an
    hour to come), the day's number (`u`), the hour that holds now (`now`) and the solar forecast from now on (`f`)."""
    out = {'k': m.get('k') or [], 's': m.get('s') or [], 'u': m.get('u', 0.0), 'now': m.get('now', -1)}
    if m.get('f'):
        out['f'] = m['f']
    return out


def request(body: dict) -> dict | None:
    """A screen's question, checked: the view, the span, how far back, and for a device or a group its statistic."""
    if not isinstance(body, dict):
        return None
    view, span = body.get('what'), body.get('span')
    if view not in VIEWS or span not in SPANS:
        return None
    try:
        back = int(body.get('back', 0))
        page = int(body.get('page', 0) or 0)
        per = int(body.get('per', 4) or 4)
    except (TypeError, ValueError):
        return None
    if not 0 <= back <= MAX_BACK[span] or page < 0 or not 1 <= per <= MAX_PER_PAGE:
        return None
    stat = str(body.get('id') or '')
    if view == 'device' and not stat:
        return None
    return {'view': view, 'span': span, 'back': back, 'page': page, 'per': per, 'id': stat}


def device_for(prefs: dict, entity: str) -> str | None:
    """The energy statistic of the device a sensor belongs to in the Energy settings: the device's own energy sensor,
    or the device whose power sensor (`stat_rate`) it is, which the live energy card's circles carry."""
    for d in prefs.get('device_consumption') or []:
        if entity and entity in (d.get('stat_consumption'), d.get('stat_rate')):
            return d.get('stat_consumption')
    return None


def now_utc() -> datetime:
    return datetime.now(timezone.utc)
