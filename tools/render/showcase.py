"""The pictures of the README and the website: one made-up home, drawn by the real firmware as a host program
(tools/render/host.py), with real photographs and real covers in it (showcase.json). No board and no Home Assistant.

    ESPHOME=<esphome> python tools/render/showcase.py [jc8012p4a1 guition] [--only home,music,door] [--skip-build]

Shots land in .esphome/showcase/out/<variant>/<name>-<light|dark>.png; the doorbell and the call are features.py's own
moments, the weather, the calendar, the robot and the screensaver the harness's (run.py), over the same program.
"""
import argparse
import asyncio
import json
import os
import shlex
import sys
import time
import urllib.request
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run  # noqa: E402
import host  # noqa: E402
import places  # noqa: E402
import features  # noqa: E402
import map_card  # noqa: E402
import map_tiles as map_pages  # noqa: E402
import media_library  # noqa: E402
import send_layout  # noqa: E402
import welcome  # noqa: E402

LIST = json.loads((HERE / 'showcase.json').read_text())
ROOT = run.REPO / '.esphome' / 'showcase'
PLAYING = 8321599
DIM, TEMP, CLIMATE, NOW = places.DIM, places.TEMP, places.CLIMATE, places.NOW
COLOUR = {'supported_color_modes': ['color_temp', 'hs'], 'min_color_temp_kelvin': 2000, 'max_color_temp_kelvin': 6500}


def fetch():
    """Every picture of showcase.json in ROOT/pictures, once."""
    folder = ROOT / 'pictures'
    folder.mkdir(parents=True, exist_ok=True)
    wanted = [(p['name'], f'https://images.unsplash.com/{p["image"]}?w={p["size"][0]}&h={p["size"][1]}&fit=crop&crop={p["crop"]}&q=90&fm=jpg')
              for p in LIST['photos']] + [(c['name'], f'https://i.scdn.co/image/{c["image"]}') for c in LIST['covers']]
    for made in LIST['made']:
        with Image.open(HERE / made['file']) as picture:
            picture.convert('RGB').resize((1280, 720), Image.BILINEAR).save(folder / f'{made["name"]}.jpg', quality=92)
    for name, url in wanted:
        path = folder / f'{name}.jpg'
        if not path.exists():
            with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'tessera-renders'}), timeout=30) as answer:
                path.write_bytes(answer.read())
            inside = next((c['inside'] for c in LIST['covers'] if c['name'] == name and 'inside' in c), None)
            if inside:
                with Image.open(path) as cover:
                    cover = cover.convert('RGB').crop(inside)
                cover.save(path, quality=95)
    return folder


def player(title, artist, album, volume):
    return {'volume_level': volume, 'is_volume_muted': False, 'media_title': title, 'media_artist': artist, 'media_album_name': album,
            'media_duration': 214, 'media_position': 81, 'media_position_updated_at': NOW.isoformat(), 'shuffle': False, 'repeat': 'off',
            'entity_picture': '/api/media_player_proxy/x?cache=1', 'supported_features': PLAYING}


# What each pictured entity shows.
SHOWS = {'media_player.living': 'himmelvibe', 'media_player.kitchen': 'breathe', 'media_player.bedroom': 'takemeaway', 'camera.garden': 'garden'}
SAM = {'latitude': 52.3645, 'longitude': 4.8790, 'entity_picture': '/api/image/serve/sam/512x512'}
HOME = {
    'climate.living': ('Heating', 'heat', {'current_temperature': 19.5, 'temperature': 21, 'hvac_action': 'heating', **CLIMATE}, {'icon': 'radiator'}),
    'light.dining': ('Dining table', 'on', {'brightness': 184, **DIM}, {'icon': 'lamp'}),
    'light.sofa': ('Sofa', 'on', {'brightness': 166, 'color_mode': 'color_temp', 'color_temp_kelvin': 2700, **COLOUR}, {'icon': 'floor-lamp'}),
    'light.kitchen': ('Kitchen', 'on', {'brightness': 217, **DIM}, {'icon': 'light-recessed'}),
    'light.hall': ('Hallway', 'off', DIM, {'icon': 'lightbulb'}),
    'switch.coffee': ('Coffee', 'on', {}, {'icon': 'coffee-maker'}),
    'vacuum.robot': ('Robot', 'cleaning', {'battery_level': 64, 'supported_features': 14204}, {}),
    'media_player.living': ('Living room', 'playing', player('Voicemail', 'THNDR, Sinne', 'Himmelvibe', 0.42), {'icon': 'speaker'}),
    'media_player.kitchen': ('Kitchen', 'playing', player('Breathe', 'THNDR', 'Breathe', 0.25), {'icon': 'speaker'}),
    'media_player.bedroom': ('Bedroom', 'playing', player('Take Me Away', 'EMMA., THNDR', 'Take Me Away', 0.18), {'icon': 'speaker'}),
    'cover.curtains': ('Curtains', 'open', {'current_position': 70, 'device_class': 'curtain', 'supported_features': 15}, {'icon': 'curtains'}),
    'cover.blind': ('Blind', 'open', {'current_position': 60, 'current_tilt_position': 50, 'device_class': 'blind', 'supported_features': 255}, {}),
    'climate.bedroom': ('Bedroom', 'heat', {'current_temperature': 18, 'temperature': 18.5, 'hvac_action': 'heating', **CLIMATE}, {'icon': 'radiator'}),
    'climate.bathroom': ('Bathroom', 'heat', {'current_temperature': 22.5, 'temperature': 23, 'hvac_action': 'idle', **CLIMATE}, {'icon': 'radiator'}),
    'fan.ceiling': ('Ceiling fan', 'on', {'percentage': 60, 'percentage_step': 20, 'supported_features': 49}, {}),
    'sensor.humidity': ('Humidity', '46', {'unit_of_measurement': '%', 'device_class': 'humidity'}, {'display': 'meter', 'icon': 'water-percent', 'min': 0, 'max': 100}),
    'lock.front': ('Front door', 'locked', {}, {}),
    'camera.garden': ('Garden', 'streaming', {}, {'display': 'live', 'refresh': 15}),
    'person.sam': ('Sam', 'home', SAM, {}),
    'sensor.living': ('Living room', '21.5', TEMP, {'icon': 'thermometer'}),
    'weather.home': ('Home', 'partlycloudy', {'temperature': 18.4, 'temperature_unit': '°C', 'humidity': 62}, {}),
    'calendar.family': ('Family', 'off', {'friendly_name': 'Family', 'supported_features': 1}, {}),
    'screen.clock': ('', '', {}, {}),
}
button = places.button
MOVIE, NIGHT = button('Movie night', 'movie-open', 'movie', color='deep-purple'), button('Good night', 'bed', 'night', color='blue')
MORNING, OFF = button('Good morning', 'white-balance-sunny', 'morning', color='deep-orange'), button('All off', 'power', 'off')
DINNER, AWAY = button('Dinner', 'silverware-fork-knife', 'dinner', color='amber'), button('Leave home', 'exit-to-app', 'away', color='teal')
SLIDER = {'controls': 'brightness'}
GLOW = {'display': 'glow'}  # the whole tile is the slider (docs/SCENES.md)
MAP = {'display': 'map', 'framing': 'person', 'distance': 'neighbourhood'}
LARGE = {
    'home': ((6, 5), [('widgets', 0, 0, 2, 5), ('console', 2, 0, 4, 2)], [
        ('screen.clock', 0, 0, 2, 1), ('weather.home', 0, 1, 2, 2), ('calendar.family', 0, 3, 2, 2),
        ('climate.living', 2, 0), ('light.dining', 3, 0), ('media_player.living', 4, 0), ('vacuum.robot', 5, 0),
        ('camera.garden', 2, 2, 2, 2), ('cover.curtains', 4, 2, 2, 1, {'controls': 'position'}), ('light.sofa', 4, 3, 1, 1, GLOW), ('lock.front', 5, 3),
        (MOVIE, 2, 4), (NIGHT, 3, 4), (MORNING, 4, 4), (OFF, 5, 4)]),
    'music': ((5, 5), [], [
        ('media_player.living', 0, 0, 3, 3, {'display': 'cover', 'controls': 'volume_playback'}),
        ('media_player.kitchen', 3, 0, 2, 2, {'display': 'cover', 'controls': 'playback'}),
        ('media_player.bedroom', 3, 2, 2, 1, {'display': 'cover', 'controls': 'playback'}),
        (MOVIE, 0, 3), (DINNER, 1, 3), ('light.sofa', 2, 3, 1, 1, GLOW), ('light.dining', 3, 3, 2, 1, SLIDER),
        ('climate.living', 0, 4, 2, 1), ('sensor.living', 2, 4, 1, 1), ('cover.curtains', 3, 4, 2, 1, {'controls': 'position'})]),
    'climate': ((4, 4), [], [
        ('climate.living', 0, 0, 2, 2, {'controls': 'setpoint_mode'}), ('climate.bedroom', 2, 0, 2, 1, {'controls': 'setpoint'}),
        ('climate.bathroom', 2, 1, 2, 1, {'controls': 'setpoint'}), ('sensor.living', 0, 2, 2, 1, {'display': 'graph'}),
        ('sensor.humidity', 2, 2), ('fan.ceiling', 3, 2), ('cover.blind', 0, 3, 2, 1, {'controls': 'position'}), ('weather.home', 2, 3, 2, 1, {'display': 'forecast'})]),
    'tiles': ((4, 4), [], [
        ('light.sofa', 0, 0, 2, 2, {'controls': 'brightness_presets', 'presets': [{'b': 100, 'k': 4000}, {'b': 70, 'k': 2700}, {'b': 30, 'k': 2200}, {'b': 60, 'h': 280, 's': 41}]}),
        ('cover.blind', 2, 0, 1, 2, {'controls': 'position'}), ('climate.living', 3, 0, 1, 2, {'controls': 'setpoint_mode'}),
        ('light.kitchen', 0, 2, 2, 1, SLIDER), ('cover.curtains', 2, 2, 2, 1),
        (MORNING, 0, 3), (AWAY, 1, 3), (MOVIE, 2, 3), (NIGHT, 3, 3)]),
}
SMALL = {
    'console': ((2, 4), [('console', 0, 0, 2, 2)], [('climate.living', 0, 0), ('media_player.living', 1, 0), (NIGHT, 0, 2), (MORNING, 1, 2), (MOVIE, 0, 3), (AWAY, 1, 3)]),
    'tiles': ((2, 3), [], [('media_player.living', 0, 0, 2, 1, {'display': 'cover', 'controls': 'playback'}), ('light.dining', 0, 1, 2, 1, SLIDER), ('cover.curtains', 0, 2), ('lock.front', 1, 2)]),
    'simple': ((2, 3), [], [('light.dining', 0, 0, 1, 1, GLOW), ('light.sofa', 1, 0, 1, 1, GLOW), ('switch.coffee', 0, 1), ('person.sam', 1, 1, 1, 1, MAP), (MOVIE, 0, 2), (NIGHT, 1, 2)]),
    'music': ((2, 3), [], [('media_player.living', 0, 0, 2, 2, {'display': 'cover', 'controls': 'volume_playback'}), ('light.sofa', 0, 2, 1, 1, GLOW), (DINNER, 1, 2)]),
}


def events():
    from datetime import timedelta
    def at(day, hour, minute, length, what, where=''):
        start = NOW.replace(hour=hour, minute=minute, second=0) + timedelta(days=day)
        return {'start': start.isoformat(), 'end': (start + timedelta(minutes=length)).isoformat(), 'summary': what, 'description': '', 'location': where}
    return [at(0, 11, 30, 45, 'Dentist'), at(0, 15, 0, 60, 'Swimming', 'Pool'), at(0, 19, 30, 120, 'Dinner with Eva'), at(1, 9, 0, 60, 'Parents evening'), at(1, 14, 0, 30, 'Pick up parcel')]


class Showcase(places.Places):
    """places.Places over this home, with a picture for every player and camera."""
    folder = None
    streets = None

    def answer(self, call):
        if call.service != 'esphome.screen_camera':
            return
        asked = run.asked(dict(call.data), self.screen)
        if asked is None:
            return
        raws, said = [], []
        for source in asked.question.sources:
            entity = source.param('entity') or source.ref
            if str(source.ref).isdigit() and int(source.ref) < len(self.tiles):
                entity = self.tiles[int(source.ref)]['entity']
                if self.tiles[int(source.ref)].get('options', {}).get('display') == 'map':
                    raws.append(lambda w, h, tile=self.tiles[int(source.ref)]: self.map(tile, (w, h), asked.question.dark))
                    said.append({})
                    continue
            raw = (self.folder / f'{SHOWS.get(entity, "himmelvibe")}.jpg').read_bytes()
            raws.append(raw)
            said.append({})
        body, _ = run.painted(asked.question, raws, said)
        self.served = getattr(self, 'served', 0) + 1
        asyncio.get_running_loop().create_task(self.later(asked, self.pictures.url(f'{self.item.key}-show-{self.served}.bmp', body)))


    def map(self, tile, size, dark):
        """Where a person is, as the add-on draws it, over the streets in ROOT/streets (map_tiles.py's --tiles)."""
        board = map_card.Board(json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board])
        states = {e: {'state': HOME[e][1], 'attributes': {'friendly_name': HOME[e][0], **HOME[e][2]}} for e in ('person.sam',)}
        states['zone.home'] = {'state': '1', 'attributes': {'friendly_name': 'Home', 'latitude': SAM['latitude'], 'longitude': SAM['longitude'], 'radius': 60}}
        if Showcase.streets is None:
            Showcase.streets = map_pages.streets_from(ROOT / 'streets')
        view = map_card.view_for(tile, states, size, board, None, False, None, None)
        streets = {key: Showcase.streets[key] for key in view.tiles() if key in Showcase.streets}
        with Image.open(self.folder / 'caller.jpg') as photo:
            face = photo.convert('RGB').crop((460, 110, 860, 510))
        return map_card.render_tile(tile, states, size, board, dark, streets, None, {'person.sam': face}, False, None, None)


def staged(pages):
    """The home, its pages and its words in places.py's place, in English, with a player's ground from its cover."""
    places.HOUSE.clear()
    places.HOUSE.update(HOME)
    places.PAGES.update({'jc8012p4a1': pages[0], 'guition': pages[1]})
    places.events = events
    places.TITLE, places.NUMBERS = 'Home', 'point'
    places.TITLES = {'music': 'Music', 'climate': 'Climate', 'tiles': 'Living room', 'simple': 'Kitchen'}
    compile_tiles, message = send_layout.compile_tiles, send_layout.state_message

    def compiled(layout, grid):
        Showcase.tiles = compile_tiles(layout, grid)
        return Showcase.tiles

    def stated(index, tile, states, extra=None, **more):
        entity = tile['entity']
        if entity.startswith('media_player.') and entity in SHOWS:
            ground = media_library.ground_colours((Showcase.folder / f'{SHOWS[entity]}.jpg').read_bytes())
            extra = {**(extra or {}), **media_library.player_extras(states[entity]['attributes'], PLAYING, ground, True)}
        return message(index, tile, states, extra or {}, **more)
    send_layout.compile_tiles, send_layout.state_message = compiled, stated


class Photos(run.Run):
    """The screensaver with one photo, over a page: run.py's own round shows it after a player it taps awake."""

    async def saver_panel(self):
        calls = []
        self.client.subscribe_service_calls(calls.append)
        await self.call('render_standby', enter=1)
        await asyncio.sleep(1)
        await self.send({'v': 1, 'op': 'saver', 'k': 'photos', 'e': 'saver.photos', 'n': '', 'x': {'pic': 'f0f0f0f0f0'}})
        end = time.monotonic() + 30
        while time.monotonic() < end:
            asked = next((read for _, read in self.unanswered(calls, 0) if read.what == 'saver.photos'), None)
            if asked:
                body, _ = run.painted(asked.question, [(Showcase.folder / 'lake.jpg').read_bytes()], [{'fit': 'cover', 'move': False}])
                await self.reply(asked, self.pictures.url('showcase-lake.bmp', body))
                await asyncio.sleep(3)
                await self.render('saver-photos')
                return
            await asyncio.sleep(.05)
        raise RuntimeError('the screensaver asked for no photo')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='*', default=['jc8012p4a1', 'guition'])
    parser.add_argument('--only', default='', help='page names, door, or a stage of run.py, by commas')
    parser.add_argument('--skip-build', action='store_true')
    parser.add_argument('--work', type=Path, default=run.REPO / '.esphome' / 'render' / 'build')
    args = parser.parse_args()
    chosen = tuple(filter(None, args.only.split(',')))
    run.BOOT_STATES = ()  # the starting screen's steps take 25 s each, and no picture here shows them
    os.environ.setdefault('KEPT_PAGES_HOST', '1')
    os.environ.setdefault('PICTURES_HOST_BYTES', str(6 << 20))
    Showcase.folder = fetch()
    given = {name: (Showcase.folder / f'{name}.jpg').read_bytes() for name in ('door', 'caller')}
    os.environ['COVER_PHOTOS'] = str(Showcase.folder)
    pictures = run.Pictures()
    real = send_layout.compile_tiles, send_layout.state_message
    for key in args.variants:
        build = host.Build(host.variant(key), tree=run.REPO, work=args.work, esphome=shlex.split(os.environ.get('ESPHOME', 'esphome')), defines=('HW_SPEAKER', 'HW_MICROPHONE'))
        started = time.monotonic()
        if not args.skip_build:
            ok, output = build.compile()
            if not ok:
                print(f'{key}: BUILD FAILED\n{output[-3000:]}', flush=True)
                continue
        out = ROOT / 'out' / key
        pages = {'jc8012p4a1': LARGE, 'guition': SMALL}[key]
        todo = []
        if not chosen or set(chosen) & set(pages):
            Showcase.chosen = tuple(name for name in chosen if name in pages)
            todo.append(('pages', lambda: Showcase(build, out, pictures, (1280, 720))))
        if key == 'jc8012p4a1' and (not chosen or 'door' in chosen):
            todo.append(('door', lambda: features.Features(build, out / 'features', pictures, given)))
        if key == 'jc8012p4a1' and (not chosen or 'energy' in chosen):
            welcome.SCENES[:] = [welcome.energy_page, welcome.meters_page]
            todo.append(('energy', lambda: welcome.Welcome(build, out / 'energy', pictures)))
        if key == 'jc8012p4a1':
            todo += [(stage, lambda stage=stage: (Photos if stage == 'saver' else run.Run)(build, out / stage, pictures, (1280, 720), stage))
                     for stage in ('weather', 'calendar', 'vacuum', 'saver') if not chosen or stage in chosen]
        for name, make in todo:
            send_layout.compile_tiles, send_layout.state_message = real
            if name == 'pages':
                staged((LARGE, SMALL))
            try:
                shot = make()
                said = asyncio.run(shot.run())
                print(f'{key} {name}: {said} {shot.warnings[:4]}', flush=True)
            except Exception as error:
                print(f'{key} {name}: stopped: {type(error).__name__}: {error}', flush=True)
        print(f'{key}: {time.monotonic() - started:.0f} s', flush=True)


if __name__ == '__main__':
    main()
