"""A player's cover tile grown large (media_large.h), drawn by the real firmware on the host with the cover painted by the
app (picture_paint's shade for its words): every state, the sizes just under the threshold, and each key under a finger.

    KEPT_PAGES_HOST=1 PICTURES_HOST_BYTES=6291456 ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" \\
      uv run --python 3.13 --with esphome==2026.11.1 --with pillow python tools/render/media_large.py jc8012p4a1 waveshare7b

The output goes to .esphome/render/large. Without the two settings the host keeps one picture of 1.3 MB at most, and a
10-inch tile's cover comes smaller, in a dark frame no such board shows.
"""
import argparse
import asyncio
import io
import json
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
import core  # noqa: E402
import media_art  # noqa: E402
import media_library  # noqa: E402
from camera_tiles import NEIGHBOURS as HOUSE  # noqa: E402
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

# The house around the tile, enough to fill the ten-inch grid.
NEIGHBOURS = HOUSE + [
    ('light.demo_kitchen', 'Kitchen', {'state': 'on', 'attributes': {'brightness': 200}}),
    ('switch.demo_coffee', 'Coffee machine', {'state': 'off', 'attributes': {}}),
    ('sensor.demo_bedroom', 'Bedroom', {'state': '19.0', 'attributes': {'unit_of_measurement': '°C'}}),
    ('binary_sensor.demo_window', 'Window', {'state': 'on', 'attributes': {'device_class': 'window'}}),
    ('light.demo_reading', 'Reading lamp', {'state': 'off', 'attributes': {}}),
    ('sensor.demo_solar', 'Solar', {'state': '1.84', 'attributes': {'unit_of_measurement': 'kW'}}),
    ('switch.demo_fan', 'Fan', {'state': 'off', 'attributes': {}}),
    ('light.demo_porch', 'Porch', {'state': 'on', 'attributes': {'brightness': 90}}),
    ('sensor.demo_co2', 'CO2', {'state': '612', 'attributes': {'unit_of_measurement': 'ppm'}}),
    ('binary_sensor.demo_garage', 'Garage', {'state': 'off', 'attributes': {'device_class': 'garage_door'}}),
    ('light.demo_stairs', 'Stairs', {'state': 'off', 'attributes': {}}),
    ('sensor.demo_water', 'Water today', {'state': '142', 'attributes': {'unit_of_measurement': 'L'}}),
    ('switch.demo_tv', 'TV', {'state': 'on', 'attributes': {}}),
    ('sensor.demo_office', 'Office', {'state': '22.4', 'attributes': {'unit_of_measurement': '°C'}}),
]


KITCHEN = 'media_player.kitchen'
FEATURES = 8321599
LONG = 'Songs for the Long Way Home, Part Two'


def cases(grid):
    """(name, size, controls, cover, state, attributes) of every picture this grid takes; cover None for a player without."""
    fits = lambda size: core.span_offered(*map(int, size.split('x')), grid)
    big = f'{grid.columns}x{grid.rows - 1}' if fits(f'{grid.columns}x{grid.rows - 1}') else '3x3'
    yield 'playing', big, 'volume_playback', 0, 'playing', {}
    yield 'long', big, 'volume_playback', 3, 'playing', {'media_title': LONG, 'media_artist': 'Harbour Lights'}
    yield 'very-long', '3x3', 'volume_playback', 1, 'playing', {'media_title': ' '.join([LONG] * 3), 'media_artist': 'Nova Coast with a band of many more names than fit on a line'}
    yield 'three', '3x3', 'volume_playback', 1, 'playing', {}
    yield 'keys', big, 'playback', 1, 'playing', {}
    yield 'volume', big, 'volume', 1, 'playing', {}
    yield 'none', big, 'none', 1, 'playing', {}
    yield 'paused', big, 'volume_playback', 0, 'paused', {'is_volume_muted': True}
    yield 'stream', big, 'volume_playback', 0, 'playing', {'media_duration': None, 'media_position': None}
    yield 'no-cover', big, 'volume_playback', None, 'playing', {}
    yield 'idle', big, 'volume_playback', None, 'idle', {'media_title': None, 'media_artist': None, 'media_album_name': None}
    yield 'off', big, 'volume_playback', None, 'off', {'media_title': None}
    yield 'unavailable', big, 'volume_playback', None, 'unavailable', {}
    for size in ('2x3', '3x2'):
        if fits(size):
            yield f'small-{size}', size, 'volume_playback', 0, 'playing', {}


class Study(run.Run):


    def answer(self, call):
        if call.service != 'esphome.screen_camera':
            return
        asked = run.asked(dict(call.data), self.screen)
        if asked is None:
            self.warnings.append(f'a question the add-on cannot read: {dict(call.data)}')
            return
        if asked.owner.kind != 'tile':
            return
        task = asyncio.get_running_loop().create_task(self.strip(asked))
        task.add_done_callback(lambda t: t.exception() and 'superseded' not in str(t.exception()) and self.warnings.append(f'answer failed: {t.exception()!r}'))

    async def strip(self, asked):
        """The page's pictures as the app answers them (picture_sources.Sources._tile_picture, picture_paint): each place
        filled, in the format the screen names first (8-bit colour), its own shade baked in. The covers at rest are drawn
        at their place's size, as Manager.rest_render draws them."""
        raws = [self.art.get(int(source.ref)) for source in asked.question.sources]
        if all(raw is None for raw in raws):
            # A player without a picture now: the add-on answers that it has none.
            async with self.turn:
                await self.reply(asked, '')
            return
        body, _ = run.painted(asked.question, raws)
        # What the firmware asked for (each place's size and shade) and what goes over the wire, beside the renders.
        self.asked = {'frames': [[place.w, place.h, place.shade] for place in asked.question.places], 'bytes': len(body)}
        self.served += 1
        url = self.pictures.url(f'{self.item.key}-rest-{self.served}.bmp', body)
        async with self.turn:
            await self.reply(asked, url)

    async def picture(self, what, tries=4):
        for attempt in range(tries):
            start = len(self.lines)
            await self.call('render_live_reset')
            try:
                await self.tile_pictures(what, start)
                await asyncio.sleep(0.8)
                return
            except RuntimeError:
                if attempt == tries - 1:
                    raise
                await asyncio.sleep(1)

    async def drive(self):
        self.served, self.turn, self.art, self.asked = 0, asyncio.Lock(), {}, []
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
        self.subscribe_logs()
        self.client.subscribe_service_calls(self.answer)
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        await self.call('render_time', epoch=int(run.MOMENT.timestamp()))
        side = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]['orientations']
        side = side['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        self.canvas = (side['width'], side['height'])
        self.sender = send_layout.api_sender(self.client, services)
        region = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)
        faults = []
        shelf = {seed: media_art.png(seed, 640) for seed in (0, 1, 3)}
        for name, size, controls, seed, state, attributes in cases(grid):
            playing = {'state': state, 'attributes': {'friendly_name': 'Living room', 'supported_features': FEATURES, 'volume_level': 0.35,
                'media_title': 'Evening Drive', 'media_artist': 'Nova Coast', 'media_album_name': media_art.ALBUMS[seed or 0][0], 'media_duration': 254,
                'media_position': 91, 'media_position_updated_at': run.MOMENT.isoformat(),
                'entity_picture': f'/api/media_player_proxy/media_player.kitchen?token=x&cache={name}', **attributes}}
            if seed is None:
                playing['attributes'].pop('entity_picture')
            states = {KITCHEN: playing}
            tiles = [dict(entity=KITCHEN, name='Living room', slot=0, options={'display': 'cover', 'size': size, 'icon': 'speaker', **({'controls': controls} if controls else {})})]
            taken = set(grid.footprint(0, size))
            for cell, (entity, label, neighbour) in zip([c for c in range(grid.slots) if c not in taken], NEIGHBOURS):
                states[entity] = neighbour
                tiles.append(dict(entity=entity, name=label, slot=cell))
            record = send_layout.migrate_legacy(dict(title='Music', tiles=tiles), grid)
            values, self.art = [], {}
            for index, tile in enumerate(send_layout.compile_tiles(record['layout'], grid)):
                value = send_layout.state_message(index, tile, states, core.extras(tile, states))
                if tile['entity'] == KITCHEN and state not in ('off', 'unavailable'):
                    value.setdefault('x', {}).update(media_library.player_extras(playing['attributes'], FEATURES, None, True))
                    if seed is not None:
                        self.art[index] = shelf[seed]
                values.append(value)
            async with self.turn:
                await self.sender.synchronize(self.inbox.object_id, record, region, values, [[{'k': 'clock'}]])
            checks = await self.self_test()
            await self.call('render_page', page=0)
            await self.page_done(0)
            if self.art:
                await self.picture(name)
            else:
                await asyncio.sleep(1)
            await self.render(name)
            if name == 'playing':
                faults += await self.fingers()
        if faults:
            raise RuntimeError('; '.join(faults))
        return len(list(cases(grid))), checks

    async def fingers(self):
        """Each key by a finger on the glass: the action Home Assistant gets. The keys' places are the layout's own."""
        heard = []
        def hear(call):
            heard.append(call.service)
            if call.service.startswith('media_player.') and call.call_id:
                self.client.send_homeassistant_action_response(call.call_id, True, '', b'')
        self.client.subscribe_service_calls(hear)
        faults = []
        width, height = self.canvas
        start = len(self.lines)
        await self.call('render_media_large')
        line = await self.until(lambda l: 'media_large ' in l, 10, 'render_media_large', start)
        for part in line.split('media_large ', 1)[1].split(';'):
            what, x, y = part.split(',')
            wanted = {'0': 'media_player.media_previous_track', '1': 'media_player.media_play_pause', '2': 'media_player.media_next_track',
                      'minus': 'media_player.volume_down', 'plus': 'media_player.volume_up'}[what.strip()]
            before = len(heard)
            await self.tap(int(x), int(y))
            await asyncio.sleep(4)  # a track key waits for what Home Assistant says after its answer, which never comes here
            got = [s for s in heard[before:] if s.startswith('media_player.')]
            if wanted not in got and not (what == '1' and 'media_player.media_pause' in got):
                faults.append(f'a tap on key {what}: {got}, not {wanted}')
        return faults


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='+')
    parser.add_argument('--out', type=Path, default=run.REPO / '.esphome' / 'render' / 'large')
    args = parser.parse_args()
    args.out = args.out.resolve()
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures = run.Pictures()
    done = []
    for key in args.variants:
        item = host.variant(key)
        build = host.Build(item, tree=run.REPO, work=None, esphome=esphome)
        started = time.monotonic()
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-3000:]}', flush=True)
            continue
        study = Study(build, args.out / key, pictures, None)
        try:
            summary = asyncio.run(study.run())
            done.append(key)
        except Exception as error:
            summary = f'stopped: {type(error).__name__}: {error}'
        print(f'{key}: {summary} ({time.monotonic() - started:.0f} s) {study.warnings}', flush=True)
    print(args.out, flush=True)


if __name__ == '__main__':
    main()
