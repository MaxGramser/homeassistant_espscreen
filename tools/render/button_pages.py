"""Render pages of button tiles (screen.button, docs/BUTTON.md) with the real firmware on the host (tools/render/host.py):
every mix of icon, name and second line on the sizes a grid takes, beside ordinary tiles, light and Dark mode.

    ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" .venv-portal/bin/python tools/render/button_pages.py waveshare7 guition cyd

The layout is sent with the app's own message builder (core.state_message). Shots land in
.esphome/button-pages/out/<variant>/<page>-<look>.png.
"""
import argparse
import asyncio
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
import send_layout  # noqa: E402

NAMES = {(1, 1): 'single', (2, 1): 'wide', (1, 2): 'tall', (2, 2): 'square'}
SCENE = {'tap': {'action': 'scene.turn_on', 'target': 'scene.movie'}}
PAGE2 = {'tap': {'page': 2}}


def button(name, icon=None, sub=None, press=SCENE, **more):
    options = {'button': {**press, **more}}
    if icon:
        options['icon'] = icon
    if sub:
        options['sub'] = f'text:{sub}'
    return 'screen.button', name, options


LIGHT = ('light.desk', 'Desk', {})
PAGES = {
    (4, 4): [('buttons', 'Buttons', [
        (button('Movie', 'movie-open', 'Scene', color='deep-orange'), (0, 0, 1, 1)), (button('', 'power', color='red'), (1, 0, 1, 1)),
        (button('All off'), (2, 0, 1, 1)), (button('Night', 'weather-night', color='indigo'), (3, 0, 1, 1)),
        (button('To the hall', 'door-open', 'Page 2', PAGE2, align='left'), (0, 1, 2, 1)),
        (button('Garage', 'garage', 'Asks first', ask=True, color='amber', align='right'), (2, 1, 2, 1)),
        (button('Living room', 'lightbulb', 'All lights', color='yellow'), (0, 2, 1, 2)),
        (button('Coming home', 'home', 'Lights, heating, music', color='green'), (1, 2, 2, 2)),
        (LIGHT, (3, 2, 1, 1)), (button('Sleep', None, None, {'tap': {'local': 'standby'}}, color='blue-grey', align='left'), (3, 3, 1, 1))])],
    (5, 5): [('buttons', 'Buttons', [
        (button('Movie', 'movie-open', 'Scene'), (0, 0, 1, 1)), (button('', 'power'), (1, 0, 1, 1)),
        (button('All off'), (2, 0, 1, 1)), (button('Night', 'weather-night'), (3, 0, 1, 1)), (LIGHT, (4, 0, 1, 1)),
        (button('To the hall', 'door-open', 'Page 2', PAGE2), (0, 1, 2, 1)), (button('Garage', None, 'Asks first', ask=True), (2, 1, 2, 1)),
        (button('Living room', 'lightbulb', 'All lights'), (0, 2, 1, 2)), (button('Coming home', 'home', 'Lights, heating, music'), (1, 2, 2, 2))])],
    (3, 3): [('buttons', 'Buttons', [
        (button('Movie', 'movie-open', 'Scene'), (0, 0, 1, 1)), (button('', 'power'), (1, 0, 1, 1)), (LIGHT, (2, 0, 1, 1)),
        (button('To the hall', 'door-open', 'Page 2', PAGE2), (0, 1, 2, 1)), (button('All off'), (2, 1, 1, 1)),
        (button('Coming home', 'home', 'Lights, heating, music'), (0, 2, 3, 1))])],
    (2, 3): [('buttons', 'Buttons', [
        (button('Movie', 'movie-open', 'Scene'), (0, 0, 1, 1)), (button('', 'power'), (1, 0, 1, 1)),
        (button('To the hall', 'door-open', 'Page 2', PAGE2), (0, 1, 2, 1)),
        (button('All off'), (0, 2, 1, 1)), (LIGHT, (1, 2, 1, 1))])],
}
# A whole dashboard: buttons among the cards a house has (lights, a thermostat, a player, the weather, a graph, a
# scene's own tile beside a button that runs one), to see that a button belongs to the rest.
def tile(entity, name, **options):
    return entity, name, options


DASH = {
    (5, 5): [
        (tile('weather.demo_outside', 'Outside', size='wide'), (0, 0, 2, 1)), (tile('climate.demo_heating', 'Heating', size='tall', icon='radiator'), (2, 0, 1, 2)),
        (tile('light.demo_table_lamp', 'Table lamp', icon='lamp'), (3, 0, 1, 1)), (button('Lights off', 'lightbulb-group', color='white'), (4, 0, 1, 1)),
        (tile('sensor.demo_temperature', 'Living room', display='graph', size='wide', icon='thermometer'), (0, 1, 2, 1)),
        (button('Movie', 'movie-open', 'Scene', color='deep-orange'), (3, 1, 1, 1)), (button('Good night', 'weather-night', color='indigo'), (4, 1, 1, 1)),
        (tile('media_player.demo_sonos', 'Sonos', size='square', icon='speaker'), (0, 2, 2, 2)), (button('All off', 'power'), (2, 2, 1, 1)),
        (tile('cover.demo_curtain', 'Curtains', size='wide', icon='curtains'), (3, 2, 2, 1)),
        (button('Garage', 'garage', 'Asks first', ask=True, color='amber'), (2, 3, 1, 1)), (tile('switch.demo_desk', 'Desk', icon='power-socket-eu'), (3, 3, 1, 1)),
        (tile('scene.demo_evening', 'Evening', icon='sofa'), (4, 3, 1, 1)),
        (button('Coming home', 'home', 'Lights, heating, music', color='green', bold=True, align='left'), (0, 4, 2, 1)),
        (button('Alarm', 'shield-home', 'Away', color='black'), (2, 4, 1, 1)), (tile('light.demo', 'Hall', icon='lamp'), (3, 4, 1, 1)),
        (button('', 'power-standby', color='red', bold=True), (4, 4, 1, 1))],
    (4, 4): [
        (tile('weather.demo_outside', 'Outside', size='wide'), (0, 0, 2, 1)), (tile('light.demo_table_lamp', 'Table lamp', icon='lamp'), (2, 0, 1, 1)),
        (button('Movie', 'movie-open', 'Scene', color='deep-orange'), (3, 0, 1, 1)),
        (tile('climate.demo_heating', 'Heating', size='tall', icon='radiator'), (0, 1, 1, 2)), (tile('switch.demo_desk', 'Desk', icon='power-socket-eu'), (1, 1, 1, 1)),
        (tile('media_player.demo_sonos', 'Sonos', size='wide', icon='speaker'), (2, 1, 2, 1)),
        (button('All off', 'power'), (1, 2, 1, 1)), (tile('scene.demo_evening', 'Evening', icon='sofa'), (2, 2, 1, 1)),
        (button('Good night', 'weather-night', color='indigo'), (3, 2, 1, 1)),
        (button('Coming home', 'home', 'Lights, heating, music', color='green', bold=True, align='left'), (0, 3, 2, 1)),
        (button('Alarm', 'shield-home', 'Away', color='black'), (2, 3, 1, 1)),
        (button('', 'power-standby', color='white'), (3, 3, 1, 1))],
    (2, 3): [
        (tile('light.demo_table_lamp', 'Table lamp', icon='lamp'), (0, 0, 1, 1)), (button('Movie', 'movie-open', 'Scene', color='deep-orange'), (1, 0, 1, 1)),
        (tile('media_player.demo_sonos', 'Sonos', size='wide', icon='speaker'), (0, 1, 2, 1)),
        (tile('climate.demo_heating', 'Heating', icon='radiator'), (0, 2, 1, 1)), (button('Good night', 'weather-night', color='indigo'), (1, 2, 1, 1))],
}
DASH[(3, 3)] = [
    (tile('light.demo_table_lamp', 'Table lamp', icon='lamp'), (0, 0, 1, 1)), (button('Movie', 'movie-open', 'Scene', color='deep-orange'), (1, 0, 1, 1)),
    (tile('scene.demo_evening', 'Evening', icon='sofa'), (2, 0, 1, 1)), (tile('media_player.demo_sonos', 'Sonos', size='wide', icon='speaker'), (0, 1, 2, 1)),
    (button('All off', 'power'), (2, 1, 1, 1)), (button('Coming home', 'home', 'Lights, heating, music', color='green', align='left'), (0, 2, 2, 1)),
    (button('', 'power-standby', color='red'), (2, 2, 1, 1))]
PAGES[(1, 4)] = [('buttons', 'Buttons', [
    (button('Movie', 'movie-open', 'Scene'), (0, 0, 1, 1)), (button('', 'power'), (0, 1, 1, 1)),
    (button('To the hall', 'door-open', 'Page 2', PAGE2), (0, 2, 1, 1)), (LIGHT, (0, 3, 1, 1))])]


class Pages(run.Run):
    def __init__(self, build, out, pictures, dashboard=False):
        super().__init__(build, out, pictures, (1280, 720))
        self.dashboard = dashboard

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
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        await self.call('render_time', epoch=int(run.MOMENT.timestamp()))
        shape = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]
        side = shape['orientations']['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        pages = [('dashboard', 'Home', DASH[(grid.columns, grid.rows)])] if self.dashboard else PAGES[(grid.columns, grid.rows)]
        self.sender = send_layout.api_sender(self.client, services)
        region = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)
        tiles = []
        for page, (_, _, cells) in enumerate(pages):
            for (entity, name, options), (c, r, w, h) in cells:
                size = NAMES.get((w, h), f'{w}x{h}')
                tiles.append(dict(entity=entity, name=name, slot=page * grid.slots + r * grid.columns + c,
                                  options={**options, **({'size': size} if size != 'single' else {})}))
        # A second page for the button that goes there.
        tiles.append(dict(entity='light.desk', name='Desk', slot=grid.slots))
        layout = dict(title='Home' if self.dashboard else 'Buttons', tiles=tiles, page_titles=[title for _, title, _ in pages] + ['Hall'])
        record = send_layout.migrate_legacy(layout, grid)
        compiled = send_layout.compile_tiles(record['layout'], grid)
        states = {'light.desk': {'state': 'on', 'attributes': {'brightness': 180, 'supported_color_modes': ['brightness'], 'color_mode': 'brightness'}},
                  **send_layout.controls_states(run.MOMENT), **send_layout.demo_states(run.MOMENT)}
        values = []
        for i, tile in enumerate(compiled):
            message = send_layout.state_message(i, tile, states)
            if tile['entity'].startswith('sensor.'):
                message['history'] = {'hours': 24, 'values': [round(20 + 1.6 * math.sin(h / 3.5) + h * 0.03, 2) for h in range(24)]}
            values.append(message)
        bars = [[{'k': 'clock'}] for _ in record['layout']['pages']]
        await self.sender.synchronize(self.inbox.object_id, record, region, values, bars)
        shots = 0
        for look in ('light', 'dark'):
            self.client.switch_command(dark.key, look == 'dark')
            await asyncio.sleep(1.0)
            await self.call('render_page', page=0)
            await self.page_done(0)
            await asyncio.sleep(0.5)
            await self.render(f"{'dashboard' if self.dashboard else 'buttons'}-{look}", timeout=6)
            shots += 1
        self.client.switch_command(dark.key, False)
        return 1, shots


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='+')
    parser.add_argument('--dashboard', action='store_true', help='a whole dashboard with buttons among other cards')
    parser.add_argument('--out', type=Path, default=run.REPO / '.esphome' / 'button-pages' / 'out')
    args = parser.parse_args()
    args.out = args.out.resolve()
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures = run.Pictures()
    for key in args.variants:
        item = host.variant(key)
        build = host.Build(item, tree=run.REPO, work=None, esphome=esphome)
        started = time.monotonic()
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-8000:]}', flush=True)
            continue
        pages = Pages(build, args.out / key, pictures, args.dashboard)
        try:
            summary = asyncio.run(pages.run())
        except Exception as error:
            summary = f'stopped: {type(error).__name__}: {error}'
        print(f'{key}: {summary} ({time.monotonic() - started:.0f} s) {pages.warnings}', flush=True)


if __name__ == '__main__':
    main()
