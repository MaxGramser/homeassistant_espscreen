"""A tile's direct controls on one page of one-row cards and one of taller cards, drawn by the real firmware on the host:
the keys that grow on large glass (ui::grown_key, docs/RESPONSIVE.md "Keys that grow on large glass") beside a board
whose keys keep the look's size.

    ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" \\
      uv run --python 3.13 --with esphome==2026.11.1 --with pillow python tools/render/control_sizes.py jc8012p4a1 jc1060p470 guition

Output: .esphome/render/control-sizes/<board>/<page>.png"""
import argparse, asyncio, json, os, shlex, sys, time
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run, host, send_layout, core  # noqa: E402,E401

HEATER = {'state': 'eco', 'attributes': {'min_temp': 40.0, 'max_temp': 70.0, 'operation_list': ['eco', 'electric', 'heat_pump', 'performance', 'off'],
          'current_temperature': 48.5, 'temperature': 55.0, 'operation_mode': 'eco', 'away_mode': 'off', 'supported_features': 15, 'target_temp_step': 0.5}}
AC = {'state': 'heat', 'attributes': {'current_temperature': 21.5, 'temperature': 21, 'min_temp': 16, 'max_temp': 32, 'target_temp_step': 0.5,
      'hvac_modes': ['off', 'heat_cool', 'cool', 'heat', 'fan_only', 'dry'], 'supported_features': 425}}
CURTAIN = {'state': 'open', 'attributes': {'current_position': 70, 'device_class': 'curtain', 'supported_features': 15}}
LAMP = {'state': 'on', 'attributes': {'brightness': 163, 'supported_color_modes': ['brightness'], 'color_mode': 'brightness'}}
SPEAKER = {'state': 'playing', 'attributes': {'volume_level': 0.3, 'is_volume_muted': False, 'media_title': 'Evening Drive', 'media_artist': 'Nova Coast', 'supported_features': 8321599}}
STATES = {'water_heater.boiler': HEATER, 'climate.airco': AC, 'cover.curtains': CURTAIN, 'light.table_lamp': LAMP, 'light.ceiling': LAMP,
          'media_player.living': SPEAKER, 'cover.blind': dict(CURTAIN, attributes=dict(CURTAIN['attributes'], device_class='blind', current_position=35)),
          'switch.coffee': {'state': 'off', 'attributes': {}}, 'sensor.outside': {'state': '7.4', 'attributes': {'unit_of_measurement': '°C', 'device_class': 'temperature'}}}
# The page as Max had it at home: one-row wide tiles, taller ones, a single cell. Placed in order where they fit.
PAGES = {
    'wide': [('water_heater.boiler', 'Boiler', '2x1', 'setpoint'), ('climate.airco', 'Airco', '2x1', 'setpoint'),
             ('water_heater.boiler', 'Boiler modes', '2x1', 'mode'), ('cover.curtains', 'Curtains', '2x1', 'position'),
             ('light.table_lamp', 'Table lamp', '2x1', 'brightness'), ('media_player.living', 'Living room', '2x1', 'volume'),
             ('media_player.living', 'Living room', '2x1', 'playback'), ('cover.blind', 'Blind', '2x1', 'buttons'),
             ('switch.coffee', 'Coffee', '1x1', None), ('sensor.outside', 'Outside', '1x1', None)],
    'tall': [('water_heater.boiler', 'Boiler', '2x2', 'setpoint_mode'), ('light.ceiling', 'Ceiling', '2x2', 'brightness'),
             ('cover.curtains', 'Curtains', '1x2', 'position'), ('climate.airco', 'Airco', '2x2', 'setpoint'),
             ('media_player.living', 'Living room', '2x2', 'volume_playback'), ('cover.blind', 'Blind', '1x2', 'buttons')],
}


def place(grid, wanted):
    taken, tiles = set(), []
    for entity, name, size, controls in wanted:
        cols, rows = map(int, size.split('x'))
        named = {(1, 1): 'single', (1, 2): 'tall', (2, 2): 'square'}.get((cols, rows))
        if (cols, rows) == (grid.wide_span, 1):
            named = 'wide'
        if named:
            size = named
        elif not core.span_offered(cols, rows, grid):
            continue
        for slot in range(grid.columns * grid.rows):
            cells = grid.footprint(slot, size)
            column, row = slot % grid.columns, slot // grid.columns
            if column + cols <= grid.columns and row + rows <= grid.rows and cells and len(cells) == cols * rows and not taken & set(cells):
                taken |= set(cells)
                tiles.append(dict(entity=entity, name=name, slot=slot, options={'size': size, **({'controls': controls} if controls else {})}))
                break
    return tiles


class Study(run.Run):
    async def drive(self):
        self.client = run.APIClient('127.0.0.1', self.item.port, None)
        for _ in range(240):
            if self.process.poll() is not None:
                raise RuntimeError(f'the program exited with {self.process.returncode}')
            try:
                await self.client.connect(login=True); break
            except Exception:
                await asyncio.sleep(0.5)
        entities, services = await self.client.list_entities_services()
        self.services = {s.name: s for s in services}
        self.inbox = next(e for e in entities if type(e).__name__ == 'TextInfo' and e.name == 'Tile settings')
        self.subscribe_logs()
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        await self.call('render_time', epoch=int(run.MOMENT.timestamp()))
        side = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]['orientations']
        side = side['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        sender = send_layout.api_sender(self.client, services)
        region = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)
        for name, wanted in PAGES.items():
            record = send_layout.migrate_legacy(dict(title='Controls', tiles=place(grid, wanted)), grid)
            values = [send_layout.state_message(i, tile, STATES, core.extras(tile, STATES))
                      for i, tile in enumerate(send_layout.compile_tiles(record['layout'], grid))]
            await sender.synchronize(self.inbox.object_id, record, region, values, [[{'k': 'clock'}]])
            await self.call('render_page', page=0)
            await self.page_done(0)
            await asyncio.sleep(1)
            await self.render(name)
        if os.environ.get('CARDS'):
            # Each tile's card (a long press opens it), then the back key: the top bar of the cards a tap opens.
            wanted = [('water_heater.boiler', 'Boiler', 'single', None), ('light.colour', 'Reading lamp', 'single', None),
                      ('cover.curtains', 'Curtains', 'single', None), ('media_player.living', 'Living room', 'single', None),
                      ('weather.outside', 'Outside', 'single', None), ('vacuum.robot', 'Pippa', 'single', None),
                      ('climate.airco', 'Airco', 'single', None)]
            wanted = [(e, n, '1x1', c) for e, n, _, c in wanted]
            STATES.update(send_layout.controls_states(run.MOMENT))
            STATES['weather.outside'] = STATES['weather.demo_outside']
            STATES['vacuum.robot'] = STATES['vacuum.demo_robot']
            STATES['light.colour'] = {'state': 'on', 'attributes': {'brightness': 200, 'supported_color_modes': ['hs', 'color_temp'], 'color_mode': 'hs',
                                      'hs_color': [30, 70], 'min_color_temp_kelvin': 2200, 'max_color_temp_kelvin': 6500,
                                      'effect_list': ['Candle', 'Rainbow', 'Sunrise'], 'supported_features': 4}}
            STATES['media_player.living'] = {'state': 'playing', 'attributes': {'volume_level': 0.3, 'is_volume_muted': False, 'media_title': 'Evening Drive',
                'media_artist': 'Nova Coast', 'source_list': ['Spotify', 'TV'], 'source': 'Spotify', 'group_members': ['media_player.living'],
                'supported_features': 8321599, 'media_duration': 254, 'media_position': 91, 'media_position_updated_at': run.MOMENT.isoformat()}}
            record = send_layout.migrate_legacy(dict(title='Cards', tiles=place(grid, wanted)), grid)
            values = [send_layout.state_message(i, tile, STATES, core.extras(tile, STATES))
                      for i, tile in enumerate(send_layout.compile_tiles(record['layout'], grid))]
            await sender.synchronize(self.inbox.object_id, record, region, values, [[{'k': 'clock'}]])
            await self.call('render_page', page=0)
            await self.page_done(0)
            await asyncio.sleep(1)
            points = await self.slots()
            for entity, (x, y) in points.items():
                await self.hold(x, y)
                await asyncio.sleep(1.5)
                await self.render(f'card-{entity.split(".")[1]}')
                await self.tap(int(os.environ.get('BACK_X', 40)), int(os.environ.get('BACK_Y', 40)))
                await asyncio.sleep(1)
        return len(PAGES), 0


def main():
    p = argparse.ArgumentParser(); p.add_argument('variants', nargs='+')
    p.add_argument('--out', type=Path, default=run.REPO / '.esphome' / 'render' / 'control-sizes'); a = p.parse_args()
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures = run.Pictures()
    for key in a.variants:
        item = host.variant(key)
        build = host.Build(item, tree=run.REPO, work=None, esphome=esphome)
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-3000:]}', flush=True); continue
        study = Study(build, a.out.resolve() / key, pictures, None)
        started = time.monotonic()
        try:
            summary = asyncio.run(study.run())
        except Exception as error:
            summary = f'stopped: {type(error).__name__}: {error}'
        print(f'{key}: {summary} ({time.monotonic() - started:.0f} s) {study.warnings}', flush=True)


if __name__ == '__main__':
    main()
