"""A look book of a theme (docs/THEMES.md): the cards a house has, on pages of the real firmware, and the cards a hold
opens, in the light and the dark look. What to look at while a theme is made, and before it is handed out.

    ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" \\
      uv run --python 3.13 --with esphome==2026.11.1 --with pillow python tools/render/theme_book.py guition --theme synth

The pictures go to .esphome/render/book/<theme>/<board>, with one sheet of them all per look (light.png, dark.png). The
house is made up: its plan, its people and its streets are drawn here. The app's part (a map, a robot's plan, a cover) is
drawn by the app's own code, in the theme's colours (theme_pictures.py), as it does for a screen with a theme.
"""
import argparse
import asyncio
import importlib.util
import io
import json
import math
import os
import shlex
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run  # noqa: E402
import host  # noqa: E402
import media_art  # noqa: E402
import send_layout  # noqa: E402
import yaml  # noqa: E402
import map_card  # noqa: E402
import history_card  # noqa: E402
import theme_pictures  # noqa: E402
import theming  # noqa: E402
import vacuum_map  # noqa: E402
import vector_tiles  # noqa: E402
from core import extras, state_message  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

# The household of the map cards' own renders. By its path: the app has a map_tiles of its own.
_spec = importlib.util.spec_from_file_location('render_map_tiles', HERE / 'map_tiles.py')
_maps = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_maps)
PHOTOS, HOUSEHOLD, fits = _maps.PHOTOS, _maps.STATES, _maps.fits
REGION = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)


def thing(state, name, **attributes):
    return {'state': state, 'attributes': {'friendly_name': name, **attributes}, 'last_changed': run.MOMENT.isoformat()}


STATES = {
    **HOUSEHOLD, **send_layout.controls_states(run.MOMENT), **send_layout.demo_states(run.MOMENT),
    'climate.living': thing('heat', 'Living room', current_temperature=20.5, temperature=21.5, min_temp=7, max_temp=30, target_temp_step=0.5,
                            hvac_action='heating', hvac_modes=['off', 'heat', 'cool', 'auto'], fan_modes=['Auto', 'Low', 'High'], fan_mode='Auto',
                            preset_modes=['eco', 'comfort', 'away'], preset_mode='comfort', supported_features=409),
    'light.dining': thing('on', 'Dining table', brightness=184, supported_color_modes=['color_temp', 'hs'], color_mode='hs', hs_color=[28, 70], rgb_color=[255, 172, 77],
                          color_temp_kelvin=2700, min_color_temp_kelvin=2000, max_color_temp_kelvin=6500),
    'light.kitchen': thing('on', 'Kitchen', brightness=110, supported_color_modes=['brightness'], color_mode='brightness'),
    'light.hall': thing('off', 'Hall', supported_color_modes=['brightness']),
    'switch.coffee': thing('on', 'Coffee machine'), 'switch.desk': thing('off', 'Desk'),
    'cover.curtains': thing('open', 'Curtains', current_position=60, device_class='curtain', supported_features=15),
    'cover.shutter': thing('open', 'Shutter', current_position=35, device_class='shutter', supported_features=15),
    'lock.front': thing('locked', 'Front door'),
    'alarm_control_panel.home': thing('disarmed', 'Alarm', supported_features=7, code_format='number', code_arm_required=False),
    'fan.bedroom': thing('on', 'Bedroom fan', percentage=66, percentage_step=33.3, supported_features=1),
    'media_player.living': thing('playing', 'Living room', volume_level=0.42, is_volume_muted=False, media_title='Evening Drive', media_artist='Nova Coast',
                                 media_album_name='Low Sun', media_duration=214, media_position=80, media_position_updated_at=run.MOMENT.isoformat(),
                                 supported_features=8321599, entity_picture='/art/0'),
    'sensor.temperature': thing('21.5', 'Bedroom', unit_of_measurement='°C', device_class='temperature', state_class='measurement'),
    'sensor.humidity': thing('48', 'Humidity', unit_of_measurement='%', device_class='humidity', state_class='measurement'),
    'sensor.power': thing('1.84', 'Solar', unit_of_measurement='kW', device_class='power', state_class='measurement'),
    'sensor.co2': thing('612', 'CO2', unit_of_measurement='ppm', device_class='carbon_dioxide', state_class='measurement'),
    'binary_sensor.window': thing('on', 'Window', device_class='window'),
    'weather.home': thing('partlycloudy', 'Weather', temperature=18.4, temperature_unit='°C', humidity=71, wind_speed=14, wind_speed_unit='km/h', wind_bearing=225,
                          pressure=1016, pressure_unit='hPa', precipitation_unit='mm', apparent_temperature=17.6, supported_features=3),
    'vacuum.robot': thing('cleaning', 'Robot', supported_features=4 | 8 | 16 | 32 | 512 | 4096 | 8192 | 16384, fan_speed='turbo', fan_speed_list=['quiet', 'balanced', 'turbo', 'max']),
}
ROBOT = {'bat': 72, 'ar': 18, 'fan': {'o': ['quiet', 'balanced', 'turbo', 'max'], 'l': ['Quiet', 'Normal', 'Turbo', 'Max']},
         'mode': {'e': 'select.robot_mode', 's': 'vac_and_mop', 'o': ['vacuum', 'vac_and_mop', 'mop'], 'l': ['Vacuum', 'Vac & mop', 'Mop'], 'r': 'vbm'},
         'vc': {'map': {'e': 'image.robot', 'm': '2026-09-15T08:00:00+00:00'}, 'pg': 45, 'ar': 18,
                'rooms': [['hall', 'Hall', 'F081A', 0], ['kitchen', 'Kitchen', 'F0B7C', 0], ['bedroom', 'Bedroom', 'F02E3', 0], ['living', 'Living room', 'F04B9', 0]],
                'rt': [['button.robot_dinner', 'After dinner'], ['button.robot_deep', 'Deep clean']]}}
# The pages: (name, its title, the tiles in the order they are put on it: entity, options). What does not fit a grid goes
# to a page after it.
PAGES = [
    ('climate', 'Climate', [('climate.living', {'size': 'square', 'controls': 'setpoint_mode'}), ('sensor.temperature', {'display': 'graph'}), ('sensor.humidity', {'display': 'watch'}),
                            ('climate.living', {'size': 'wide', 'controls': 'setpoint'})]),
    ('lights', 'Lights', [('light.dining', {'size': 'tall', 'controls': 'brightness'}), ('light.kitchen', {'inline': 'slider'}), ('light.hall', {}),
                          ('light.dining', {'size': 'wide', 'controls': 'brightness'}), ('light.kitchen', {})]),
    ('switches', 'Switches', [('switch.coffee', {'size': 'wide', 'controls': 'toggle'}), ('switch.desk', {}), ('fan.bedroom', {'inline': 'slider'}),
                              ('scene.demo_evening', {}), ('binary_sensor.window', {}), ('fan.bedroom', {'size': 'tall', 'controls': 'speed'})]),
    ('robot', 'Robot', [('vacuum.robot', {'size': 'square', 'controls': 'map'}), ('vacuum.robot', {}), ('vacuum.robot', {'size': 'wide', 'controls': 'buttons'})]),
    ('robot-rooms', 'Robot', [('vacuum.robot', {'size': 'square', 'controls': 'map_rooms'}), ('timer.demo', {}), ('sensor.co2', {}), ('vacuum.robot', {'size': 'wide', 'controls': 'rooms'})]),
    ('map', 'Family', [('person.alex', {'size': 'square', 'display': 'map', 'map': ['person.jo', 'person.sam', 'person.robin']}), ('person.jo', {}), ('person.sam', {})]),
    ('media', 'Music', [('media_player.living', {'size': 'square', 'controls': 'volume_playback'}), ('media_player.living', {'size': 'wide', 'controls': 'playback'}),
                        ('media_player.living', {'display': 'cover'})]),
    ('covers', 'Covers', [('cover.curtains', {'size': 'tall', 'controls': 'position'}), ('cover.shutter', {'size': 'tall', 'controls': 'buttons'}),
                          ('lock.front', {}), ('alarm_control_panel.home', {})]),
    ('weather', 'Outside', [('weather.home', {'size': 'square', 'display': 'forecast'}), ('sun.sun', {}), ('sun.sun', {'size': 'wide', 'display': 'sunpath'})]),
    ('sensors', 'House', [('sensor.power', {'size': 'wide', 'display': 'graph'}), ('sensor.co2', {'display': 'watch'}), ('sensor.temperature', {}),
                          ('sensor.humidity', {'display': 'meter'}), ('binary_sensor.window', {}), ('number.demo_target', {}), ('select.demo_mode', {})]),
    ('clock', 'Clock', [('screen.clock', {'size': 'wide', 'display': 'digital'}), ('screen.clock', {'display': 'analog'}), ('screen.clock', {'size': 'square', 'display': 'dial'})]),
]
# The cards a hold opens: (name, the page it stands on, its entity).
CARDS = [('climate', 'climate', 'climate.living'), ('light', 'lights', 'light.dining'), ('robot', 'robot', 'vacuum.robot'), ('media', 'media', 'media_player.living'),
         ('cover', 'covers', 'cover.curtains'), ('lock', 'covers', 'lock.front'), ('alarm', 'covers', 'alarm_control_panel.home'), ('weather', 'weather', 'weather.home'),
         ('fan', 'switches', 'fan.bedroom'), ('history', 'sensors', 'sensor.co2')]


def plan():
    """A robot's floor plan as its integration draws one, in loud colours."""
    cells = Image.new('RGBA', (160, 84), (0, 0, 0, 0))
    draw, wall = ImageDraw.Draw(cells), (93, 109, 126, 255)
    for box, colour in [((2, 2, 60, 22), (165, 105, 189, 255)), ((2, 22, 50, 82), (217, 136, 128, 255)), ((50, 50, 96, 82), (240, 178, 122, 255)),
                        ((60, 2, 158, 82), (133, 193, 233, 255)), ((50, 22, 60, 50), (133, 193, 233, 255))]:
        draw.rectangle(box, fill=colour, outline=wall)
    draw.rectangle((60, 30, 96, 50), fill=wall)
    out = io.BytesIO()
    cells.resize((640, 336), Image.NEAREST).save(out, 'PNG')
    return vacuum_map.read(out.getvalue())


def streets(keys):
    """Vector tiles of a town that does not exist: a grid of streets that leans, a ring road, two canals and a park."""
    home, zoom = HOUSEHOLD['zone.home']['attributes'], 14
    cx, cy = (n / 256 for n in map_card.world(home['latitude'], home['longitude'], zoom))
    lean = lambda x, y: (cx + x * math.cos(.35) - y * math.sin(.35), cy + x * math.sin(.35) + y * math.cos(.35))
    road = lambda kind, points: ('streets', vector_tiles.Feature(2, {'kind': kind}, [[lean(*p) for p in points]]))

    def area(layer, kind, points):
        ring = [lean(*p) for p in points]
        ring.append(ring[0])
        turned = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(ring, ring[1:]))
        return layer, vector_tiles.Feature(3, {'kind': kind}, [ring if turned > 0 else ring[::-1]])
    made = [road('primary' if n % 6 == 0 else 'tertiary' if n % 3 == 0 else 'residential', [(-4, n * .11), (4, n * .11 + .05)]) for n in range(-30, 31)]
    made += [road('primary' if n % 7 == 0 else 'residential', [(n * .17, -4), (n * .17 - .06, 4)]) for n in range(-20, 21)]
    made.append(road('motorway', [(1.9 * math.cos(a / 12), 1.5 * math.sin(a / 12)) for a in range(76)]))
    for x in (.62, -1.25):
        side = lambda edge: [(x + edge + .12 * math.sin(t / 3), t / 4) for t in range(-16, 17)]
        made.append(area('water_polygons', 'water', side(-.05) + side(.05)[::-1]))
    made.append(area('land', 'park', [(-.9, .25), (-.35, .2), (-.3, .8), (-.8, .95)]))
    out = {}
    for z, x, y in keys:
        k, layers = 2 ** (z - zoom), {}
        for layer, f in made:
            parts = [[((px * k - x) * 4096, (py * k - y) * 4096) for px, py in part] for part in f.parts]
            layers.setdefault(layer, (4096, []))[1].append(vector_tiles.Feature(f.kind, f.tags, parts))
        out[z, x, y] = layers
    return out


def theme_view(name):
    """What the app keeps of a theme (plugin_theme.Look.view), for the pictures it draws; None for the standard."""
    path = (Path(name) if '/' in name else run.REPO / 'packages/themes' / name) / 'theme.yaml'
    if name == 'standard' or not path.is_file():
        return None
    theme = theming.read((yaml.safe_load(path.read_text()).get('smart_display') or {}).get('theme') or {})
    return {'key': Path(name).name, 'colors': {role.upper(): list(value) for role, value in theme['colors'].items()}, 'states': theme['states']}


class Book(run.Run):
    def __init__(self, build, out, pictures, theme, pages):
        super().__init__(build, out, pictures, (1280, 720))
        self.inks, self.plan = theme_pictures.inks(theme_view(theme)), plan()
        self.chosen = [page for page in PAGES if not pages or page[0] in pages]

    def split(self, grid):
        """The pages as this grid holds them: what does not fit one goes to a page after it."""
        pages = []
        for name, title, cards in self.chosen:
            count, cards = 1, list(cards)
            while cards:
                taken, later, cells = set(), [], range(grid.slots)
                here = []
                for entity, options in cards:
                    size = options.get('size', 'single')
                    slot = next((c for c in cells if c not in taken and fits(grid, c, size, taken, cells)), None)
                    if slot is None:
                        later.append((entity, options))
                    else:
                        here.append((entity, options, slot))
                        taken |= set(grid.footprint(slot, size))
                if not here:
                    self.warnings.append(f'{name}: {", ".join(e for e, _ in later)} fits no page of this grid')
                    break
                pages.append((name if count == 1 else f'{name}-{count}', title, here))
                count, cards = count + 1, later
        return pages

    def history(self, call):
        """The day of a sensor whose card opened, as the app tells it."""
        data = dict(call.data)
        entity, hours = data['entity'], int(data['hours'])
        attributes = STATES[entity]['attributes']
        start, end = history_card.window(hours, run.MOMENT)
        base = float(STATES[entity]['state'])
        changes = [(start + n * 300, round(base * (1 + .2 * math.sin(n / 40) + .05 * math.sin(n / 7)), 2)) for n in range(hours * 12 + 1)]
        message = history_card.line(entity, hours, changes, start, end, run.MOMENT.tzinfo, None, attributes.get('unit_of_measurement', ''))
        return self.sender.auxiliary({**message, 'view': int(data.get('view', 0))}, session=data.get('session'), revision=data.get('rev'))

    def answer(self, call):
        if call.service == 'esphome.screen_history' and dict(call.data).get('entity', '').startswith('sensor.'):
            task = asyncio.get_running_loop().create_task(self.history(call))
            task.add_done_callback(lambda t: t.exception() and self.warnings.append(f'history failed: {t.exception()!r}'))
            return
        if call.service != 'esphome.screen_camera':
            return
        asked = run.asked(dict(call.data), self.screen)
        if asked:
            task = asyncio.get_running_loop().create_task(self.paint(asked))
            task.add_done_callback(lambda t: t.exception() and 'superseded' not in str(t.exception()) and self.warnings.append(f'answer failed: {t.exception()!r}'))

    async def paint(self, asked):
        """The picture a question asks for, drawn as the app draws each kind."""
        question, dark = asked.question, asked.question.dark
        raws = []
        for source, place in zip(question.sources, question.places):
            tile = self.compiled[int(source.ref)] if source.kind in ('tile', 'map') and source.ref.isdigit() else None
            if tile and tile['entity'].startswith('person.'):
                raws.append(lambda w, h, tile=tile: self.map(tile, (w, h), dark))
            elif source.kind == 'vacuum' or tile and tile['entity'].startswith('vacuum.'):
                look = self.inks.plan_look(dark, place.ground) if self.inks else None
                raws.append(lambda w, h, ground=place.ground, look=look: vacuum_map.render(self.plan, (w, h), ground, dark, False, look))
            else:
                raws.append(media_art.png(0, 480))
        body, _ = run.painted(question, raws)
        self.served += 1
        async with self.turn:
            await self.reply(asked, self.pictures.url(f'book-{self.served}.bmp', body))

    def map(self, tile, size, dark):
        view = map_card.view_for(tile, STATES, size, self.board)
        photos = {e: PHOTOS[e] for e in map_card.pictures_wanted(tile, STATES) if e in PHOTOS}
        return map_card.render_tile(tile, STATES, size, self.board, dark, streets(view.tiles()), None, photos, inks=self.inks)

    async def drive(self):
        self.served, self.turn = 0, asyncio.Lock()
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
        named = lambda name: next((e for e in entities if getattr(e, 'name', '') == name), None)
        self.inbox, self.dark_switch = named('Tile settings'), named('Dark mode')
        self.subscribe_logs()
        self.client.subscribe_service_calls(self.answer)
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        # No finger touches the glass for minutes: it would go home to page 1 by itself.
        if home := named('Back to page 1'):
            self.client.switch_command(home.key, False)
        await self.call('render_time', epoch=int(run.MOMENT.timestamp()))
        shape = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]
        side = shape['orientations']['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        self.canvas, self.board = (side['width'], side['height']), map_card.Board(shape)
        self.sender = send_layout.api_sender(self.client, services)
        shots = 0
        # A screen holds only so many pages: as many at a time as this grid has.
        pages = self.split(grid)
        for start in range(0, len(pages), grid.pages):
            batch = pages[start:start + grid.pages]
            await self.lay_out(batch, grid)
            for dark in (False, True):
                self.client.switch_command(self.dark_switch.key, dark)
                await asyncio.sleep(1.2)
                look = 'dark' if dark else 'light'
                for page, (name, *_) in enumerate(batch):
                    await self.call('render_page', page=page)
                    await self.page_done(page)
                    await asyncio.sleep(1.2)
                    await self.keep(f'{name}-{look}')
                    shots += 1
                    for card, on, entity in CARDS:
                        if on == name and 'card' in self.item_kinds:
                            shots += await self.card(f'card-{card}-{look}', entity)
            self.client.switch_command(self.dark_switch.key, False)
        return len(pages), shots

    item_kinds = ('page', 'card')

    async def keep(self, name):
        """A picture once the glass rests, or as it is where something keeps moving on it."""
        try:
            await self.render(name, timeout=6)
        except RuntimeError:
            (await self.snapshot(self.out / f'{name}.ppm')).save(self.out / f'{name}.png')
            (self.out / f'{name}.ppm').unlink(missing_ok=True)

    async def lay_out(self, batch, grid):
        tiles = []
        for page, (_, _, cards) in enumerate(batch):
            for entity, options, slot in cards:
                name = STATES.get(entity, {}).get('attributes', {}).get('friendly_name') or entity.split('.')[1].replace('_', ' ').capitalize()
                tiles.append(dict(entity=entity, name='' if entity.startswith('screen.') else name, slot=page * grid.slots + slot, options=dict(options)))
        record = send_layout.migrate_legacy(dict(title=batch[0][1], tiles=tiles, pages=len(batch)), grid)
        for page, (_, title, _) in zip(record['layout']['pages'], batch):
            page['topbar']['title'] = {'source': 'text', 'text': title}
        self.compiled = send_layout.compile_tiles(record['layout'], grid)
        now = run.MOMENT
        forecast, hourly = send_layout.demo_forecast(now), send_layout.demo_hourly(now)
        values = []
        for index, tile in enumerate(self.compiled):
            domain = tile['entity'].split('.')[0]
            more = ROBOT if domain == 'vacuum' else \
                extras(tile, STATES, *((forecast, None, hourly, now) if domain == 'weather' else ()), **({'week': True} if domain == 'weather' else {}))
            message = state_message(index, tile, STATES, more, **({'week': True} if domain == 'weather' else {}))
            if tile['entity'] == 'media_player.living':
                message.setdefault('x', {})['g'] = '2B484F,121E20'
            if (tile.get('options') or {}).get('display') == 'graph':
                base = float(STATES[tile['entity']]['state'])
                message['history'] = {'hours': 24, 'values': [round(base * (1 + .16 * math.sin(n / 3.2) + .05 * math.sin(n * 1.7)), 2) for n in range(24)]}
            values.append(message)
        bars = [[{'k': 'clock'}] for _ in record['layout']['pages']]
        async with self.turn:
            await self.sender.synchronize(self.inbox.object_id, record, REGION, values, bars)

    async def card(self, name, entity):
        """The card a hold opens, and home again."""
        spots = await self.slots()
        if entity not in spots:
            self.warnings.append(f'{entity} is not on the glass for {name}')
            return 0
        await self.hold(*spots[entity])
        await asyncio.sleep(1.4)
        await self.keep(name)
        await self.call('render_close_cards')
        await asyncio.sleep(0.6)
        return 1


def sheet(out, look, columns=6):
    names = [name for name, *_ in PAGES]
    page_of = lambda stem: next((n for n in range(len(names) - 1, -1, -1) if stem.startswith(names[n])), 100)
    paths = sorted((p for p in out.glob(f'*-{look}.png')), key=lambda p: (page_of(p.stem), p.stem))
    if not paths:
        return
    pictures = [Image.open(p).convert('RGB') for p in paths]
    w, h, gap = *pictures[0].size, 20
    rows = -(-len(pictures) // columns)
    image = Image.new('RGB', (columns * (w + gap) + gap, rows * (h + gap) + gap), '#808080')
    for n, picture in enumerate(pictures):
        image.paste(picture, (gap + n % columns * (w + gap), gap + n // columns * (h + gap)))
    image.save(out / f'{look}.png')


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('variants', nargs='+')
    parser.add_argument('--theme', default='standard', help='one of packages/themes, or the path of a folder with a theme.yaml: a plugin you are making')
    parser.add_argument('--pages', help='only these pages, with a comma between them: ' + ', '.join(name for name, *_ in PAGES))
    parser.add_argument('--out', type=Path, default=run.REPO / '.esphome/render/book')
    parser.add_argument('--work', type=Path, help='where the host builds go (default: a folder of the theme\'s own beside --out)')
    parser.add_argument('--flat', action='store_true', help='<out>/<variant>, without a folder for the theme between them')
    parser.add_argument('--port-base', type=int)
    args = parser.parse_args()
    os.environ['THEME'] = args.theme
    if args.port_base:
        host.PORT_BASE = args.port_base
    failed, pictures = False, run.Pictures()
    for key in args.variants:
        item = host.variant(key)
        if not run.free(item.port):
            raise SystemExit(f'port {item.port} is in use; stop what listens there first')
        work = (args.work or args.out.parent / f'build-book-{Path(args.theme).name}').resolve()
        build = host.Build(item, tree=run.REPO, work=work, esphome=shlex.split(os.environ.get('ESPHOME', 'esphome')))
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-2000:]}')
            failed = True
            continue
        out, started = ((args.out if args.flat else args.out / Path(args.theme).name) / key).resolve(), time.monotonic()
        book = Book(build, out, pictures, args.theme, args.pages.split(',') if args.pages else None)
        try:
            summary = asyncio.run(book.run())
        except Exception as error:
            summary, failed = f'{type(error).__name__}: {error}', True
        for look in ('light', 'dark'):
            sheet(out, look)
        print(f'{key}: {summary} in {time.monotonic() - started:.0f} s; {out}')
        for line in [*book.failures, *book.warnings]:
            print(f'  {line}')
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
