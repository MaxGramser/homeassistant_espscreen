"""Render the energy history (module energy_history, docs/ENERGY_HISTORY.md) with the real firmware on the host
(tools/render/host.py), driven as a person drives it: a tap on the energy card's house, a step back to yesterday, the
Solar and Devices tabs, a week and a month, a group of devices opened and paged, and a device of its own.

    python3 tools/render/energy_history.py guition jc8012p4a1 waveshare35 jc4880p443-portrait
    python3 tools/render/energy_history.py --home-meter guition   # a whole-home meter too: the Home layer

Every answer is the app's own (screen_manager/app/energy_history.py, message) over statistics made up here for the
bench's Energy settings with a few more devices, some of them inside a room, so the list has groups and pages. The keys
are tapped where the firmware says they stand (its host log, "energy-history: <key> at x,y").
"""
import argparse
import asyncio
import json
import math
import os
import re
import shlex
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run  # noqa: E402
import host  # noqa: E402
import send_layout  # noqa: E402
import core  # noqa: E402
import energy_history as eh  # noqa: E402  (screen_manager/app, on run's path)
from PIL import Image  # noqa: E402

FIXTURES = run.REPO / 'tests/fixtures/energy'
HOME_METER = False  # --home-meter: the house has a whole-home meter that counts a little more than its sources explain
KEY = re.compile(r'energy-history: (\S+) at (\d+),(\d+)')
CIRCLE = re.compile(r'energy: circle (\S+) at (\d+),(\d+)')
LAYOUT = re.compile(r'energy-layout: (T|B|K) (\d+) (-?\d+) (-?\d+),(-?\d+),(-?\d+),(-?\d+)(?: \[(.*)\])?')


def last_layout(lines):
    """The card's last whole layout in the log (tell_layout): {id: (kind, parent, box, words)}."""
    found, block = None, None
    for line in lines:
        if 'energy-layout: begin' in line:
            block = {}
        elif 'energy-layout: end' in line:
            if block is not None:
                found = block
            block = None
        elif block is not None:
            m = LAYOUT.search(line)
            if m:
                block[int(m[2])] = (m[1], int(m[3]), tuple(int(m[i]) for i in range(4, 8)), m[8] or '')
    return found


def layout_faults(parts, width, height):
    """What is wrong with a layout as LVGL placed it: a part past the glass, a word over a word, a word half on a card
    or key it does not belong to, two cards or keys partly over each other, two places to tap over each other. And the
    words cut short (their dots). A place to tap that shows nothing (K) may reach under a word."""
    def ancestors(i):
        out = set()
        while i in parts and parts[i][1] > 0:
            i = parts[i][1]
            out.add(i)
        return out

    def meets(a, b):
        return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]

    def inside(a, b):
        return b[0] <= a[0] and a[2] <= b[2] and b[1] <= a[1] and a[3] <= b[3]

    faults, cut = [], []
    words = {i: p for i, p in parts.items() if p[0] == 'T' and p[3].strip()}
    boxes = {i: p for i, p in parts.items() if p[0] == 'B'}
    taps = {i: p for i, p in parts.items() if p[0] == 'K'}
    for i, (kind, _, box, text) in parts.items():
        if box[0] < 0 or box[1] < 0 or box[2] >= width or box[3] >= height:
            faults.append(f'{kind} [{text}] {box} past the glass {width}x{height}')
    for i, (_, _, box, text) in words.items():
        if text.endswith('...'):
            cut.append(text)
    ids = sorted(words)
    for n, i in enumerate(ids):
        for j in ids[n + 1:]:
            if meets(words[i][2], words[j][2]):
                faults.append(f'[{words[i][3]}] {words[i][2]} over [{words[j][3]}] {words[j][2]}')
    for i, (_, _, box, text) in words.items():
        mine = ancestors(i)
        for j, (_, _, card, _) in boxes.items():
            if j not in mine and meets(box, card) and not inside(box, card):
                faults.append(f'[{text}] {box} half on a card or key {card}')
    ids = sorted(boxes)
    for n, i in enumerate(ids):
        for j in ids[n + 1:]:
            a, b = boxes[i][2], boxes[j][2]
            if i in ancestors(j) or j in ancestors(i) or inside(a, b) or inside(b, a):
                continue
            if meets(a, b):
                faults.append(f'box {a} partly over box {b}')
    # Two places to tap over each other: a finger between them cannot say which it meant.
    ids = sorted(taps)
    for n, i in enumerate(ids):
        for j in ids[n + 1:]:
            a, b = taps[i][2], taps[j][2]
            if not (i in ancestors(j) or j in ancestors(i)) and meets(a, b):
                faults.append(f'tap area {a} over tap area {b}')
    return faults, cut


def prefs_and_states():
    """The bench's Energy settings with a kitchen and a living room of devices inside them, and more on their own."""
    data = json.loads((FIXTURES / 'full-noon.json').read_text())
    prefs, states = data['prefs'], dict(data['states'])
    devices = list(prefs['device_consumption'])
    rooms = {'kitchen': ['dishwasher', 'oven', 'fridge', 'kettle', 'coffee_machine', 'microwave'],
             'living_room': ['tv', 'speakers', 'lamps', 'game_console']}
    known = {d['stat_consumption'] for d in devices}
    for room, inside in rooms.items():
        devices.append({'stat_consumption': f'sensor.{room}_energy', 'name': room.replace('_', ' ').capitalize()})
        for name in inside:
            stat = f'sensor.{name}_energy'
            entry = next((d for d in devices if d['stat_consumption'] == stat), None)
            if entry is None:
                entry = {'stat_consumption': stat}
                devices.append(entry)
            entry['included_in_stat'] = f'sensor.{room}_energy'
    for extra in ('dryer', 'boiler', 'freezer', 'aquarium', 'dehumidifier', 'ventilation', 'robot_vacuum', 'garden_pump'):
        if f'sensor.{extra}_energy' not in known:
            devices.append({'stat_consumption': f'sensor.{extra}_energy'})
    prefs = {**prefs, 'device_consumption': devices}
    # The battery a usable capacity, so Storage says what it holds and when it is full (10 kWh, as the mockups had).
    prefs['energy_sources'] = [{**s, 'capacity': 10} if s.get('type') == 'battery' else s for s in prefs['energy_sources']]
    if HOME_METER:
        prefs['energy_sources'] = list(prefs['energy_sources']) + [{'type': 'home', 'stat_energy_to': 'sensor.home_meter'}]
    for d in devices:
        stat = d['stat_consumption']
        name = stat.split('.', 1)[1].removesuffix('_energy').replace('_', ' ').capitalize()
        states.setdefault(stat, {'state': '0', 'attributes': {'friendly_name': name, 'unit_of_measurement': 'kWh'}})
    return prefs, states


def hour_profile(hour, day):
    """One hour of a September day in kWh: the house, the sun, the battery and what each device took."""
    sway = 0.85 + 0.3 * ((day * 37) % 11) / 10
    sun = max(0.0, math.sin((hour + 0.5 - 6.5) / 13 * math.pi)) * 1.25 * (0.6 + 0.4 * ((day * 13) % 7) / 6)
    load = (0.28 + 0.95 * math.exp(-((hour - 19) / 2.2) ** 2) + 0.45 * math.exp(-((hour - 8) / 1.4) ** 2)) * sway
    washer = 1.2 if hour == 12 and day % 3 == 0 else 0.0
    ev = 3.4 if hour in (1, 2) and day % 4 == 1 else 0.0
    load += washer + ev
    to_battery = min(0.4, max(0.0, sun - load)) if 10 <= hour <= 14 else 0.0
    from_battery = 0.3 if 19 <= hour <= 22 else 0.0
    from_grid = max(0.0, load - sun - from_battery + to_battery)
    to_grid = max(0.0, sun - load - to_battery + from_battery)
    rest = max(0.0, load - washer - ev) * 0.55  # what the measured devices take of the rest; the house has more
    devices = {
        'heat_pump': rest * 0.32, 'washing_machine': washer + 0.004, 'wallbox_charging': ev,
        'dishwasher': 0.9 if hour == 20 and day % 2 == 0 else 0.002, 'oven': 1.1 if hour == 18 and day % 3 == 1 else 0.0,
        'fridge': 0.045, 'kettle': 0.12 if hour in (7, 16) else 0.0, 'coffee_machine': 0.08 if hour in (7, 9) else 0.0,
        'microwave': 0.1 if hour == 12 else 0.0, 'office': 0.09 if 9 <= hour <= 17 else 0.01, 'tv': 0.11 if 19 <= hour <= 23 else 0.004,
        'speakers': 0.02, 'lamps': 0.06 if hour >= 18 else 0.0, 'game_console': 0.15 if hour in (20, 21) and day % 2 else 0.0,
        'dryer': 1.4 if hour == 14 and day % 3 == 0 else 0.0, 'boiler': 0.25 if hour in (6, 7, 21) else 0.01, 'freezer': 0.035,
        'aquarium': 0.03, 'dehumidifier': 0.05 if hour % 3 == 0 else 0.0, 'ventilation': 0.025, 'robot_vacuum': 0.04 if hour == 11 else 0.0,
        'garden_pump': 0.2 if hour == 17 and day % 2 else 0.0,
    }
    devices['kitchen'] = sum(devices[n] for n in ('dishwasher', 'oven', 'fridge', 'kettle', 'coffee_machine', 'microwave')) + 0.02
    devices['living_room'] = sum(devices[n] for n in ('tv', 'speakers', 'lamps', 'game_console')) + 0.01
    return {'grid': from_grid, 'export': to_grid, 'solar': sun, 'battery_out': from_battery, 'battery_in': to_battery,
            'home': load + 0.15, **{f'dev:{k}': v for k, v in devices.items()}}


def charge(prefs, w):
    """The battery's mean charge per bucket (the recorder's mean of stat_soc), from the profile's flows: 40 % at the
    start of the day, what went in and out of a 10 kWh battery since."""
    src = eh.sources(prefs)
    socs = [b.soc for b in src.batteries if b.soc]
    if not socs or w.span == 'year':
        return {}
    moment = int(run.MOMENT.timestamp())
    ends = w.starts[1:] + [int(w.end.timestamp())]
    out = []
    for begin, finish in zip(w.starts, ends):
        if begin > moment:
            out.append(None)
            continue
        hours, total = 0, 0.0
        for hour_start in range(begin, finish, 3600):
            if hour_start > moment:
                break
            hour = int(time.strftime('%H', time.gmtime(hour_start + 7200)))
            soc = 40.0
            for h in range(hour + 1):
                p = hour_profile(h, hour_start // 86400)
                soc = min(100.0, max(5.0, soc + (p['battery_in'] * 0.95 - p['battery_out']) * 10))
            total += soc
            hours += 1
        out.append(round(total / hours, 1) if hours else None)
    return {s: out for s in socs}


def charge_at_moment():
    """The battery's charge at the render's moment, on the same line as `charge` draws, so the ring sits on it."""
    moment = int(run.MOMENT.timestamp())
    hour = int(time.strftime('%H', time.gmtime(moment + 7200)))
    soc = 40.0
    for h in range(hour + 1):
        p = hour_profile(h, moment // 86400)
        soc = min(100.0, max(5.0, soc + (p['battery_in'] * 0.95 - p['battery_out']) * 10))
    return round(soc, 1)


def statistics(prefs, w):
    """recorder/statistics_during_period's answer for the window, from the profile above, with no rows after now."""
    src = eh.sources(prefs)
    roles = {}
    for stat in src.from_grid: roles[stat] = 'grid'
    for stat in src.to_grid: roles[stat] = 'export'
    for stat in src.solar: roles[stat] = 'solar'
    for stat in src.from_battery: roles[stat] = 'battery_out'
    for stat in src.to_battery: roles[stat] = 'battery_in'
    for stat in src.home: roles[stat] = 'home'
    for d in src.devices: roles[d.stat] = 'dev:' + d.stat.split('.', 1)[1].removesuffix('_energy').removesuffix('_charging_energy')
    roles = {stat: ('dev:wallbox_charging' if 'wallbox' in stat else role) for stat, role in roles.items()}
    moment = int(run.MOMENT.timestamp())
    out = {stat: [] for stat in roles}
    ends = w.starts[1:] + [int(w.end.timestamp())]
    for begin, finish in zip(w.starts, ends):
        if begin > moment:
            break
        sums = {}
        for hour_start in range(begin, finish, 3600):
            if hour_start > moment:
                break
            local = time.localtime(hour_start)
            profile = hour_profile(int(time.strftime('%H', time.gmtime(hour_start + 7200))), hour_start // 86400)
            for key, value in profile.items():
                sums[key] = sums.get(key, 0.0) + value
        for stat, role in roles.items():
            out[stat].append({'start': begin * 1000, 'end': finish * 1000, 'change': round(sums.get(role, 0.0), 4)})
    return out


class Study(run.Run):
    def __init__(self, build, out, pictures):
        super().__init__(build, out, pictures, (1280, 720))
        self.prefs, self.house_states = prefs_and_states()
        self.keys = {}

    def answer(self, call):
        if call.service != 'esphome.screen_energy':
            return
        data = dict(call.data)
        asked = eh.request(data)
        if not asked:
            self.warnings.append(f'a question the app would refuse: {data}')
            return
        w = eh.window(asked['span'], asked['back'], run.MOMENT, run.MOMENT.tzinfo)
        src = eh.sources(self.prefs)
        changes = eh.changes(statistics(self.prefs, w), w)
        stat = eh.device_for(self.prefs, asked['id']) or asked['id'] if asked['id'] else ''
        fc = None
        if asked['view'] == 'solar' and w.now_index >= 0:
            fc = [round(max(0.0, math.sin((h + 0.5 - 6.5) / 13 * math.pi)) * 1.25, 3) if h >= w.now_index else 0.0 for h in range(len(w.starts))]
        socs = now = None
        if asked['view'] == 'storage':
            import energy_flow
            socs = charge(self.prefs, w)
            states = {**self.house_states}
            for b in src.batteries:
                if b.soc:
                    states[b.soc] = {**states.get(b.soc, {}), 'state': str(charge_at_moment())}
            now = eh.charge_now(src, states, power_w=energy_flow.power_w)
            now['at'] = run.MOMENT.timestamp()
        message = eh.message(asked['view'], w, src, changes, glyph=None, icons=eh.names(src, self.house_states),
                             device=stat if asked['view'] == 'device' else '', group=stat if asked['view'] == 'devices' else '',
                             page=asked['page'], per=asked['per'], fc=fc, charge=socs, now=now)
        if asked['id']:
            message['id'] = asked['id']
        task = asyncio.get_running_loop().create_task(
            self.sender.auxiliary({**message, 'view': int(data.get('view', 0))}, session=data.get('session'), revision=data.get('rev')))
        task.add_done_callback(lambda t: t.exception() and self.warnings.append(f'energy failed: {t.exception()!r}'))

    async def render(self, name, keep=True, timeout=25):
        """A shot, and for a shot of the card the audit of its layout (layout_faults): a fault is a warning of the run,
        the words cut short go in layout.txt beside the shots."""
        image = await super().render(name, keep, timeout)
        if not name.startswith('tiles'):
            parts = last_layout(self.lines)
            if parts is None:
                self.warnings.append(f'{name}: no layout in the log')
            else:
                faults, cut = layout_faults(parts, *image.size)
                self.warnings += [f'{name}: {fault}' for fault in faults]
                with open(self.out / 'layout.txt', 'a') as report:
                    report.write(f'{name}: {len(faults)} faults, cut: {cut}\n' + ''.join(f'  {f}\n' for f in faults))
        return image

    def where(self, start):
        """The keys the card told of since `start`, by name; the newest wins."""
        found = {}
        for line in self.lines[start:]:
            m = KEY.search(line)
            if m:
                found[m[1]] = (int(m[2]), int(m[3]))
        return found

    async def press(self, name, start, shot, wait=1.5):
        keys = self.where(start)
        if name == 'row-device':
            name = next((k for k in keys if k.startswith('row-') and not k.endswith(('kitchen_energy', 'living_room_energy'))), name)
        if name not in keys:
            # A list that fits on one page has no keys to turn it: on a big glass the kitchen's six devices do.
            if name in ('page-down', 'page-up') and not any(k.startswith('page-') for k in keys):
                return False
            self.warnings.append(f'no key {name} (keys: {sorted(keys)})')
            return False
        mark = len(self.lines)
        await self.tap(*keys[name])
        await asyncio.sleep(wait)
        # A step without a shot only moves the card on (back to the day and to Usage after Storage).
        if shot:
            await self.render(shot, timeout=8)
        self.mark = mark
        return bool(shot)

    async def drive(self):
        self.client = run.APIClient('127.0.0.1', self.item.port, None)
        for _ in range(240):
            if self.process.poll() is not None:
                raise RuntimeError(f'the program exited with {self.process.returncode}')
            try:
                await self.client.connect(login=True)
                break
            except Exception:
                await asyncio.sleep(0.5)
        entities, services = await self.client.list_entities_services()
        self.services = {s.name: s for s in services}
        self.inbox = next(e for e in entities if type(e).__name__ == 'TextInfo' and e.name == 'Tile settings')
        dark = next(e for e in entities if getattr(e, 'name', '') == 'Dark mode')
        self.subscribe_logs()
        self.client.subscribe_service_calls(self.answer)
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        await self.call('render_time', epoch=int(run.MOMENT.timestamp()))
        shape = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]
        side = shape['orientations']['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        self.sender = send_layout.api_sender(self.client, services)
        region = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)
        # Page 1: the energy card. Page 2: Used today and Solar today, each two cells wide, as the editor starts them.
        today_tiles = [dict(entity='screen.energy_today', name='', slot=grid.slots, options={'size': 'wide'}),
                       dict(entity='screen.solar_today', name='', slot=grid.slots + grid.columns * max(1, grid.rows // 2), options={'size': 'wide'})]
        record = send_layout.migrate_legacy(dict(title='Energy', tiles=[dict(entity='screen.energy', name='', slot=0, options={'size': 'full'})] + today_tiles), grid)
        compiled = send_layout.compile_tiles(record['layout'], grid)
        w0 = eh.window('day', 0, run.MOMENT, run.MOMENT.tzinfo)
        today = eh.changes(statistics(self.prefs, w0), w0)
        fc = [round(max(0.0, math.sin((h + 0.5 - 6.5) / 13 * math.pi)) * 1.25, 3) if h >= w0.now_index else 0.0 for h in range(len(w0.starts))]
        values = []
        for i, tile in enumerate(compiled):
            if tile['entity'] in eh.TILES:
                view = 'solar' if tile['entity'] == 'screen.solar_today' else 'usage'
                extra = {'et': eh.tile(eh.message(view, w0, eh.sources(self.prefs), today, fc=fc if view == 'solar' else None))}
            else:
                extra = core.extras(tile, self.house_states, energy=self.prefs)
            values.append(send_layout.state_message(i, tile, self.house_states, extra))
        bars = [[{'k': 'clock'}] for _ in record['layout']['pages']]
        await self.sender.synchronize(self.inbox.object_id, record, region, values, bars)
        shots = 0
        for look in ('light', 'dark'):
            if look == 'dark':
                self.client.switch_command(dark.key, True)
                await asyncio.sleep(1.0)
            start = len(self.lines)
            await self.call('render_page', page=0)
            await self.page_done(0)
            await asyncio.sleep(1.0)
            # A glass of ink prints later than a lit one draws: the circles come into the log when the card is drawn.
            circles = {}
            for _ in range(20):
                # Logged once per scene: a card drawn before this page was asked for logged them earlier, so read all.
                circles = {m[1]: (int(m[2]), int(m[3])) for line in self.lines for m in [CIRCLE.search(line)] if m}
                if 'house' in circles:
                    break
                await asyncio.sleep(0.5)
            house = circles.get('house')
            if not house:
                self.warnings.append('no circles in the log')
                continue
            # A tap beside the circles (the diagram's top left corner, where none stands) opens the card's card too.
            if look == 'light':
                corner = (min(c[0] for c in circles.values()), min(c[1] for c in circles.values()))
                await self.tap(*corner)
                await asyncio.sleep(2.0)
                await self.render('beside-the-circles-light', timeout=8)
                shots += 1
                await self.tap(30, 30)
                await asyncio.sleep(0.8)
            mark = len(self.lines)
            await self.tap(*house)
            await asyncio.sleep(2.0)
            await self.render(f'usage-today-{look}', timeout=8)
            shots += 1
            steps = [('tab-storage', f'storage-today-{look}'), ('earlier', f'storage-yesterday-{look}'),
                     ('span-month', f'storage-month-{look}'), ('span-year', f'storage-year-{look}'),
                     ('span-day', None), ('tab-usage', None),
                     ('earlier', f'usage-yesterday-{look}'), ('tab-solar', f'solar-yesterday-{look}'),
                     ('span-week', f'solar-week-{look}'), ('tab-devices', f'devices-week-{look}'),
                     ('span-month', f'devices-month-{look}'), ('earlier', f'devices-last-month-{look}'),
                     ('row-sensor.kitchen_energy', f'kitchen-{look}'), ('page-down', f'kitchen-page-2-{look}'),
                     ('back', f'devices-back-{look}'), ('row-device', f'device-{look}'),
                     ('span-year', f'device-year-{look}'), ('back', f'device-back-{look}')]
            if look == 'dark':
                steps = steps[:1] + [('tab-usage', None), ('earlier', f'usage-yesterday-{look}'),
                                     ('tab-solar', f'solar-yesterday-{look}'), ('span-week', f'solar-week-{look}')]
            for key, shot in steps:
                pressed = await self.press(key, mark, shot)
                if pressed:
                    shots += 1
                if pressed or not shot:
                    mark = self.mark
            await self.tap(30, 30)
            await asyncio.sleep(0.8)
            # The page of Used today and Solar today, and a tap on the first, which opens today's use.
            await self.call('render_page', page=1)
            await self.page_done(1)
            await asyncio.sleep(0.8)
            await self.render(f'tiles-{look}', timeout=8)
            shots += 1
            if look == 'light':
                await self.call('render_tap_tile', index=1) if 'render_tap_tile' in self.services else None
            await self.call('render_page', page=0)
            await self.page_done(0)
        self.client.switch_command(dark.key, False)
        return 1, shots


def sheet(out, key):
    """All shots of a variant side by side, in the order they were taken."""
    shots = sorted((out / key).glob('*.png'), key=lambda p: p.stat().st_mtime)
    if not shots:
        return
    images = [Image.open(p) for p in shots]
    w, h = max(i.width for i in images), max(i.height for i in images)
    columns = 4
    rows = (len(images) + columns - 1) // columns
    canvas = Image.new('RGB', (columns * (w + 16) + 16, rows * (h + 16) + 16), (60, 60, 60))
    for n, image in enumerate(images):
        canvas.paste(image, (16 + (n % columns) * (w + 16), 16 + (n // columns) * (h + 16)))
    canvas.save(out / f'{key}-sheet.png')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='+')
    parser.add_argument('--out', type=Path, default=run.REPO / '.esphome' / 'energy-history' / 'out')
    parser.add_argument('--work', type=Path, help='where the host builds go (default: .esphome/render/build)')
    parser.add_argument('--home-meter', action='store_true', help='give the house a whole-home meter (the Home layer)')
    args = parser.parse_args()
    global HOME_METER
    HOME_METER = args.home_meter
    args.out = args.out.resolve()
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures = run.Pictures()
    for key in args.variants:
        item = host.variant(key)
        build = host.Build(item, tree=run.REPO, work=args.work, esphome=esphome)
        started = time.monotonic()
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-6000:]}', flush=True)
            continue
        study = Study(build, args.out / key, pictures)
        try:
            summary = asyncio.run(study.run())
            sheet(args.out, key)
        except Exception as error:
            summary = f'stopped: {type(error).__name__}: {error}'
        print(f'{key}: {summary} ({time.monotonic() - started:.0f} s) {study.warnings}', flush=True)


if __name__ == '__main__':
    main()
