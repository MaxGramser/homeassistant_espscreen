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
from dataclasses import dataclass
from datetime import datetime, timedelta, timezone, tzinfo

# The event a screen asks with, and the word its hello says when its firmware draws the card (module energy_history).
EVENT = 'esphome.screen_energy'
FEATURE = 'energy_history'
# The screen cards that show today's use and today's solar with their hours (catalogue/screen.yaml); a layout with one
# of them, or with the live energy card, may ask for the whole house.
TILES = ('screen.energy_today', 'screen.solar_today')
SPANS = ('day', 'week', 'month', 'year')
VIEWS = ('usage', 'solar', 'devices', 'device')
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
class Sources:
    from_grid: list[str]
    to_grid: list[str]
    solar: list[str]
    from_battery: list[str]
    to_battery: list[str]
    devices: list[Device]
    forecasts: list[str]  # the config entries of the solar forecasts

    def ids(self) -> list[str]:
        out = self.from_grid + self.to_grid + self.solar + self.from_battery + self.to_battery + [d.stat for d in self.devices]
        return sorted(set(i for i in out if i))


def sources(prefs: dict) -> Sources:
    """The energy statistics of each kind in the Energy settings (energy/get_prefs).

    A grid is one connection with an import and an export statistic; before Home Assistant 2026.3 it held lists of
    them (`flow_from`, `flow_to`), which this reads too. A battery is a pair of totals or, since 2026, four statistics
    per direction; those are summed to the pair, which leaves `inferConsumption` the same split."""
    out = Sources([], [], [], [], [], [], [])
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
        elif kind == 'battery':
            out.from_battery += [source.get('stat_energy_from'), source.get('stat_energy_to_home'), source.get('stat_energy_to_grid')]
            out.to_battery += [source.get('stat_energy_to'), source.get('stat_energy_from_grid'), source.get('stat_energy_from_solar')]
    for kind in ('from_grid', 'to_grid', 'solar', 'from_battery', 'to_battery'):
        setattr(out, kind, [s for s in getattr(out, kind) if isinstance(s, str) and s])
    listed = [d for d in prefs.get('device_consumption') or [] if isinstance(d.get('stat_consumption'), str)]
    stats = {d['stat_consumption'] for d in listed}
    for order, d in enumerate(listed):
        parent = d.get('included_in_stat')
        out.devices.append(Device(d['stat_consumption'], (d.get('name') or '').strip(), parent if parent in stats else None, order))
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

def infer_consumption(from_grid: float, to_grid: float, solar: float, from_battery: float, to_battery: float) -> dict:
    """inferConsumption: one bucket's energy split into flows, in Home Assistant's order of priority (solar to the
    battery, solar to the grid, the battery to the grid, the grid to the battery, then the house from solar, the
    battery and the grid). The excess of the grid over the house charges the battery first."""
    to_grid, to_battery = max(to_grid, 0.0), max(to_battery, 0.0)
    solar, from_grid, from_battery = max(solar, 0.0), max(from_grid, 0.0), max(from_battery, 0.0)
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


def _summed(data: dict, ids: list[str], n: int) -> list[float]:
    out = [0.0] * n
    for stat in ids:
        for i, value in enumerate(data.get(stat) or []):
            if value is not None:
                out[i] += value
    return out


def flows(src: Sources, data: dict, n: int) -> list[dict]:
    """inferConsumption for every bucket (getSummedData sums the statistics of a kind first)."""
    kinds = {k: _summed(data, getattr(src, k), n) for k in ('from_grid', 'to_grid', 'solar', 'from_battery', 'to_battery')}
    return [infer_consumption(kinds['from_grid'][i], kinds['to_grid'][i], kinds['solar'][i],
                              kinds['from_battery'][i], kinds['to_battery'][i]) for i in range(n)]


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
            device: str = '', group: str = '', page: int = 0, per: int = 4, fc: list[float] | None = None) -> dict:
    """What the card draws (op `energy`, page_receiver.cpp): the period (`span`, `back`, `t0`, `o`, `n`, `now`), the
    bars from the bottom up (`s`, a list of series in the order of `k`, the colours' keys), the totals of `k` (`tot`; the page protocol keeps `v` for itself),
    the house's use (`u`) and for the devices view a page of rows (`d`) with the page (`pg`, `pages`)."""
    n = len(w.starts)
    out = {'op': 'energy', 'what': view, 'span': w.span, 'back': w.back, 't0': w.starts[0], 'o': w.offset, 'n': n,
           'now': w.now_index}
    sources_ids = src.from_grid + src.to_grid + src.solar + src.from_battery + src.to_battery
    known = _known(data, sources_ids, n)
    split = flows(src, data, n)
    used = [max(f['used_total'], 0.0) for f in split]
    out['u'] = _round(sum(used))
    if view == 'usage':
        keys = []
        if src.solar:
            keys.append(('solar', 'used_solar'))
        if src.from_battery or src.to_battery:
            keys.append(('battery', 'used_battery'))
        keys.append(('grid', 'used_grid'))
        out['k'] = [k for k, _ in keys]
        out['s'] = [[_round(split[i][field]) if known[i] else None for i in range(n)] for _, field in keys]
        out['tot'] = [_round(sum(split[i][field] for i in range(n))) for _, field in keys]
    elif view == 'solar':
        made = _summed(data, src.solar, n)
        exported = [split[i]['solar_to_grid'] for i in range(n)]
        mine = [max(made[i] - exported[i], 0.0) for i in range(n)]
        solar_known = _known(data, src.solar, n)
        out['k'] = ['solar', 'return']
        out['s'] = [[_round(v) if solar_known[i] else None for i, v in enumerate(series)] for series in (mine, exported)]
        out['tot'] = [_round(sum(mine)), _round(sum(exported))]
        out['u'] = _round(sum(made))
        if fc:
            out['f'] = [_round(v) for v in fc]
    elif view == 'device':
        own = own_use(src, data, n).get(device)
        if own is None:
            return {**out, 'error': 'unknown'}
        dev = next(d for d in src.devices if d.stat == device)
        device_known = _known(data, [device], n)
        out['id'] = device
        out['k'] = ['c%d' % (dev.order % 9)]
        out['s'] = [[_round(v) if device_known[i] else None for i, v in enumerate(own)]]
        out['tot'] = [_round(sum(own))]
        out['u'] = out['tot'][0]
        out['name'] = _name(dev, icons)[:NAME_BYTES]
    elif view == 'devices':
        own = own_use(src, data, n)
        level = [d for d in src.devices if d.parent == (group or None)]
        if group:
            parent = next((d for d in src.devices if d.stat == group), None)
            if parent is None:
                return {**out, 'error': 'unknown'}
            out['id'] = group
            out['name'] = _name(parent, icons)[:NAME_BYTES]
            # A device with devices inside it: those, and what it measures that none of them does.
            whole = sum(v or 0.0 for v in data.get(group) or [])
            out['u'] = _round(whole)
            base = whole
        else:
            base = sum(used)
        totals = []
        for d in level:
            # A device's place in the list is all it measures, the devices inside it included; it opens them.
            inside = [c for c in src.devices if c.parent == d.stat]
            value = sum(v or 0.0 for v in data.get(d.stat) or []) if inside else sum(own[d.stat])
            totals.append((d, max(value, 0.0), len(_all_inside(src, d.stat))))
        # A device that used nothing in the period takes no row: a long list then holds what counts.
        totals = [t for t in totals if t[1] >= 0.0005]
        totals.sort(key=lambda item: (-item[1], item[0].order))
        tracked = sum(t[1] for t in totals)
        out['t'] = _round(tracked)
        out['x'] = _round(max(base - tracked, 0.0))
        out['max'] = _round(totals[0][1]) if totals else 0.0
        per = max(1, min(int(per), MAX_PER_PAGE))
        pages = max(1, -(-len(totals) // per))
        page = max(0, min(int(page), pages - 1))
        out['pg'], out['pages'], out['per'] = page, pages, per
        rows = []
        for d, value, count in totals[page * per:(page + 1) * per]:
            row = {'e': d.stat, 'n': _name(d, icons)[:NAME_BYTES], 'v': _round(value), 'c': d.order % 9}
            if count:
                row['in'] = count
            icon = (icons or {}).get(d.stat, {}).get('icon')
            code = glyph(icon) if glyph and icon else None
            if code:
                row['i'] = code
            rows.append(row)
        out['d'] = rows
    else:
        raise ValueError(view)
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
    """computeEnergyLabel: the name in the Energy settings, else the sensor's name, else its id."""
    return d.name or ((icons or {}).get(d.stat) or {}).get('name') or d.stat


def names(src: Sources, states: dict) -> dict:
    """A device sensor's friendly name and icon, for rows and titles."""
    out = {}
    for d in src.devices:
        attrs = (states.get(d.stat) or {}).get('attributes') or {}
        out[d.stat] = {'name': attrs.get('friendly_name') or '', 'icon': attrs.get('icon') or 'mdi:flash'}
    return out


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
