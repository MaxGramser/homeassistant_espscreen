"""The pictures of the website's gallery: showcase.py's home on more pages, more boards and at rest.

    ESPHOME=<esphome> python tools/render/gallery.py [jc8012p4a1 guition waveshare43 jc8012p4a1-portrait] [--only skies,clocks] [--skip-build]

Shots land in .esphome/gallery/out/<variant>/<name>-<light|dark>.png, and the screen at rest as saver-<name>.png. Pictures
beside showcase.json's own (a cat, a feeder, a driveway) are read from .esphome/showcase/pictures.
"""
import argparse
import asyncio
import os
import shlex
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import run as harness

# GALLERY_TIME=21:42 is what the made-up home's clock says; the modules below take it when they are read.
if os.environ.get('GALLERY_TIME'):
    hour, minute = map(int, os.environ['GALLERY_TIME'].split(':'))
    harness.MOMENT = harness.MOMENT.replace(hour=hour, minute=minute)

import showcase
from showcase import (AWAY, CLIMATE, COLOUR, DIM, DINNER, GLOW, HOME, MAP, MORNING, MOVIE, NIGHT, OFF, SHOWS, SLIDER, TEMP,
                      host, places, run, send_layout)

ROOT = run.REPO / '.esphome' / 'gallery'


def lamp(name, brightness, hue=None, saturation=80, kelvin=2700, icon='lightbulb'):
    colour = {'color_mode': 'hs', 'hs_color': [hue, saturation]} if hue is not None else {'color_mode': 'color_temp', 'color_temp_kelvin': kelvin}
    return name, 'on', {'brightness': round(brightness * 2.55), **colour, **COLOUR}, {'icon': icon}


def sky(name, word, degrees, clouds, **more):
    return name, word, {'friendly_name': name, 'temperature': degrees, 'temperature_unit': '°C', 'cloud_coverage': clouds, 'wind_speed': 12,
                        'wind_speed_unit': 'km/h', 'wind_bearing': 250, 'supported_features': 3, **more}, {}


def number(name, value, unit, kind, icon, **more):
    return name, str(value), {'unit_of_measurement': unit, **({'device_class': kind} if kind else {}), 'state_class': 'measurement'}, {'icon': icon, **more}


MORE = {
    'light.wall': lamp('Wall', 82, 262, 70, icon='wall-sconce'), 'light.desk': lamp('Desk', 64, 190, 76, icon='desk-lamp'),
    'light.shelf': lamp('Shelf', 74, 326, 68, icon='led-strip-variant'), 'light.tv': lamp('Behind the TV', 90, 222, 84, icon='television-ambient-light'),
    'light.plant': lamp('Plants', 58, 128, 62, icon='flower'), 'light.window': lamp('Window', 70, 14, 84, icon='string-lights'),
    'light.reading': lamp('Reading', 88, kelvin=3000, icon='floor-lamp'), 'light.pendant': lamp('Dining table', 46, kelvin=2300, icon='ceiling-light'),
    'light.bed': lamp('Bedside', 38, kelvin=2300, icon='lamp'), 'weather.oslo': sky('Oslo', 'snowy', -4, 95), 'weather.lisbon': sky('Lisbon', 'sunny', 27, 4), 'weather.bergen': sky('Bergen', 'rainy', 11, 100),
    'weather.singapore': sky('Singapore', 'lightning-rainy', 29, 100), 'weather.tokyo': sky('Tokyo', 'clear-night', 16, 0),
    'weather.amsterdam': sky('Amsterdam', 'partlycloudy', 18, 45), 'weather.edinburgh': sky('Edinburgh', 'cloudy', 9, 85), 'weather.night': sky('Outside', 'clear-night', 12, 5), 'weather.now': sky('Outside', 'partlycloudy', 18, 40),
    'camera.driveway': ('Driveway', 'streaming', {}, {'display': 'live', 'refresh': 15}), 'camera.sofa': ('Living room', 'streaming', {}, {'display': 'live', 'refresh': 15}),
    'camera.feeder': ('Bird feeder', 'streaming', {}, {'display': 'live', 'refresh': 15}), 'camera.door': ('Front door', 'streaming', {}, {'display': 'live', 'refresh': 15}),
    'lock.back': ('Back door', 'locked', {}, {}), 'light.porch': ('Porch light', 'on', {'brightness': 199, **DIM}, {'icon': 'outdoor-lamp'}),
    'sensor.car': number('Car', 78, '%', 'battery', 'car-electric', display='meter', meter='bar', min=0, max=100),
    'sensor.solar': number('Solar', 3420, 'W', 'power', 'solar-power', display='meter', min=0, max=5000),
    'sensor.co2': number('CO2', 640, 'ppm', 'carbon_dioxide', 'molecule-co2', display='meter', meter='bar', min=400, max=1600, segments=3, colors=['green', 'orange', 'red'], thresholds=[900, 1300]),
    'sensor.outside': number('Garden', 18.2, '°C', 'temperature', 'thermometer', display='meter', meter='tape', min=-5, max=30),
    'sensor.pool': number('Pool', 27.5, '°C', 'temperature', 'pool-thermometer', display='meter', min=15, max=35),
}
PICTURES = {'camera.driveway': 'driveway', 'camera.sofa': 'cat', 'camera.feeder': 'feeder', 'camera.door': 'door'}
SKY, COVER = {'display': 'sky'}, {'display': 'cover', 'controls': 'playback'}
LARGE_COVER = {'display': 'cover', 'controls': 'volume_playback'}
face = lambda key, column, row, columns=1, rows=1: ('screen.clock', column, row, columns, rows, {'display': key})

PAGES = {
    'jc8012p4a1': {
        'lamps': ((4, 3), [], [('light.wall', 0, 0, 2, 1, GLOW), ('light.desk', 2, 0, 1, 1, GLOW), ('light.shelf', 3, 0, 1, 2, GLOW),
                               ('light.window', 0, 1, 1, 1, GLOW), ('light.tv', 1, 1, 2, 1, GLOW), ('light.plant', 0, 2, 1, 1, GLOW),
                               ('light.reading', 1, 2, 1, 1, GLOW), ('light.pendant', 2, 2, 2, 1, GLOW)]),
        'skies': ((3, 3), [], [('weather.amsterdam', 0, 0, 2, 1, SKY), ('weather.oslo', 2, 0, 1, 1, SKY), ('weather.lisbon', 0, 1, 1, 1, SKY),
                               ('weather.singapore', 1, 1, 1, 2, SKY), ('weather.tokyo', 2, 1, 1, 1, SKY), ('weather.bergen', 0, 2, 1, 1, SKY), ('weather.edinburgh', 2, 2, 1, 1, SKY)]),
        'clocks': ((4, 3), [], [face('fan', 0, 0), face('stack', 1, 0), face('sun', 2, 0), face('pride', 3, 0), face('ring', 0, 1), face('words', 1, 1),
                                face('onedot', 2, 1), face('lcd', 3, 1), face('dial', 0, 2), face('flip', 1, 2), face('analog', 2, 2), face('wander', 3, 2)]),
        'cameras': ((4, 4), [], [('camera.driveway', 0, 0, 2, 2), ('camera.sofa', 2, 0, 2, 2), ('camera.feeder', 0, 2, 2, 2),
                                 ('lock.front', 2, 2), ('lock.back', 3, 2), ('light.porch', 2, 3, 1, 1, GLOW), ('person.sam', 3, 3)]),
        'evening': ((6, 4), [], [('media_player.living', 0, 0, 2, 2, LARGE_COVER), ('weather.night', 2, 0, 2, 1, SKY), ('screen.clock', 4, 0, 2, 1, {'display': 'ring'}),
                                 ('light.wall', 2, 1, 1, 1, GLOW), ('light.window', 3, 1, 1, 1, GLOW), ('person.sam', 4, 1, 2, 2, MAP),
                                 ('light.shelf', 0, 2, 1, 1, GLOW), ('light.reading', 1, 2, 1, 1, GLOW), ('climate.living', 2, 2, 2, 1, {'controls': 'setpoint'}),
                                 (MOVIE, 0, 3), (NIGHT, 1, 3), ('cover.curtains', 2, 3, 2, 1, {'controls': 'position'}), ('lock.front', 4, 3), (OFF, 5, 3)]),
        'covers': ((5, 4), [], [('media_player.kitchen', 0, 0, 3, 3, LARGE_COVER), ('media_player.bedroom', 3, 0, 2, 2, COVER), ('media_player.living', 3, 2, 2, 2, COVER),
                                ('light.shelf', 0, 3, 1, 1, GLOW), ('light.tv', 1, 3, 1, 1, GLOW), (DINNER, 2, 3)]),
        'map': ((4, 4), [], [('person.sam', 0, 0, 3, 4, MAP), ('weather.now', 3, 0, 1, 1, SKY), ('sensor.car', 3, 1), ('lock.front', 3, 2), ('camera.driveway', 3, 3)]),
        'kitchen': ((6, 4), [('console', 0, 0, 6, 2)], [('climate.living', 0, 0), ('light.kitchen', 1, 0), ('media_player.kitchen', 2, 0), ('vacuum.robot', 3, 0),
                    ('weather.now', 0, 2, 2, 2, SKY), ('calendar.family', 2, 2, 2, 2), ('switch.coffee', 4, 2), ('sensor.co2', 5, 2), (MORNING, 4, 3), (AWAY, 5, 3)]),
    },
    'guition': {
        'glow': ((2, 3), [], [('light.wall', 0, 0, 2, 1, GLOW), ('light.window', 0, 1, 1, 1, GLOW), ('light.desk', 1, 1, 1, 1, GLOW), ('light.reading', 0, 2, 2, 1, GLOW)]),
        'sky': ((2, 3), [], [('weather.now', 0, 0, 2, 2, SKY), ('sensor.outside', 0, 2), ('light.porch', 1, 2, 1, 1, GLOW)]),
        'cat': ((2, 3), [], [('camera.sofa', 0, 0, 2, 2), ('vacuum.robot', 0, 2), ('light.sofa', 1, 2, 1, 1, GLOW)]),
        'feeder': ((2, 3), [], [('camera.feeder', 0, 0, 2, 2), ('sensor.outside', 0, 2, 2, 1)]),
        'map': ((2, 3), [], [('person.sam', 0, 0, 2, 2, MAP), ('lock.front', 0, 2), ('light.porch', 1, 2, 1, 1, GLOW)]),
        'clocks': ((2, 2), [], [face('fan', 0, 0), face('sun', 1, 0), face('words', 0, 1), face('pride', 1, 1)]),
        'rings': ((2, 2), [], [('sensor.solar', 0, 0), ('sensor.pool', 1, 0), ('sensor.humidity', 0, 1), ('sensor.co2', 1, 1)]),
        'bedroom': ((2, 3), [], [('weather.night', 0, 0, 2, 1, SKY), ('light.bed', 0, 1, 2, 1, GLOW), ('lock.front', 0, 2), (NIGHT, 1, 2)]),
    },
    'waveshare43': {
        'desk': ((3, 3), [], [('weather.now', 0, 0, 2, 1, SKY), ('screen.clock', 2, 0, 1, 1, {'display': 'fan'}), ('media_player.kitchen', 0, 1, 2, 2, LARGE_COVER),
                              ('light.desk', 2, 1, 1, 1, GLOW), ('light.shelf', 2, 2, 1, 1, GLOW)]),
        'night': ((3, 3), [], [('light.wall', 0, 0, 2, 1, GLOW), ('screen.clock', 2, 0, 1, 1, {'display': 'lcd'}), ('weather.night', 0, 1, 1, 2, SKY), ('media_player.bedroom', 1, 1, 2, 1, COVER),
                               ('light.window', 1, 2, 1, 1, GLOW), (NIGHT, 2, 2)]),
        'console': ((3, 4), [('console', 0, 0, 3, 2)], [('climate.living', 0, 0), ('light.dining', 1, 0), ('media_player.living', 2, 0), ('light.sofa', 0, 2, 1, 1, GLOW),
                             ('cover.curtains', 1, 2, 2, 1), (MOVIE, 0, 3), (NIGHT, 1, 3), (MORNING, 2, 3)]),
    },
    'jc8012p4a1-portrait': {
        'hall': ((4, 7), [('console', 0, 0, 4, 2)], [('climate.living', 0, 0), ('light.dining', 1, 0), ('media_player.living', 2, 0), ('vacuum.robot', 3, 0),
                 ('weather.now', 0, 2, 2, 2, SKY), ('person.sam', 2, 2, 2, 2, MAP), ('camera.feeder', 0, 4, 2, 2),
                 ('light.wall', 2, 4, 2, 1, GLOW), ('light.window', 2, 5, 1, 1, GLOW), ('lock.front', 3, 5), (MORNING, 0, 6), (MOVIE, 1, 6), (NIGHT, 2, 6), (AWAY, 3, 6)]),
        'family': ((4, 7), [], [('screen.clock', 0, 0, 2, 1, {'display': 'stack'}), ('weather.now', 2, 0, 2, 1, SKY), ('calendar.family', 0, 1, 2, 3), ('person.sam', 2, 1, 2, 3, MAP),
                   ('media_player.living', 0, 4, 4, 2, LARGE_COVER), ('light.shelf', 0, 6, 1, 1, GLOW), ('light.reading', 1, 6, 1, 1, GLOW), ('lock.front', 2, 6), (OFF, 3, 6)]),
    },
}
TITLES = {'lamps': 'Living room', 'skies': 'Weather', 'clocks': 'Clocks', 'cameras': 'Cameras', 'evening': 'Evening', 'covers': 'Music', 'map': 'Family', 'kitchen': 'Kitchen',
          'glow': 'Lights', 'sky': 'Outside', 'cat': 'Living room', 'feeder': 'Garden', 'rings': 'Sensors', 'bedroom': 'Bedroom', 'desk': 'Office', 'night': 'Bedroom', 'console': 'Living room', 'hall': 'Home', 'family': 'Home'}


def clock(name, look='dark', **more):
    return {'k': 'clock', 'cf': {'f': name, 'n': 12 if name == 'classic' else 4, 's': 1, 'm': 1, 'l': look, **more}}


def weather(word, degrees, rise='06:40', down='20:10', **air):
    return {'k': 'clock', 'w': f'{degrees}°', 'sky': {'c': word, 'a': {'t': degrees, **air}, 'sr': rise, 'ss': down}}


SAVERS = {
    'bauhaus': clock('bauhaus', 'light'), 'glass': clock('glass'), 'classic': {**clock('classic'), 'w': '18°'}, 'sun': clock('sun', sr='07:14', ss='19:52'), 'words': clock('words'), 'fan': clock('fan'),
    'lcd': clock('lcd'), 'pride': clock('pride'), 'stack': clock('stack'), 'wander': clock('wander'),
    'sky-sunset': weather('partlycloudy', 17, '05:40', '10:14', c=35, w=3), 'sky-night': weather('clear-night', 9, '10:50', '09:20', c=0),
    'sky-storm': weather('lightning-rainy', 14, r=6, c=100, w=9, b=250), 'sky-snow': weather('snowy', -3, r=2, c=100, w=3, b=250),
}


class Gallery(showcase.Showcase):
    """The pages, then the screen at rest."""
    savers, pages = (), True

    async def first_page(self):
        """The connection and one page, for a run of savers alone."""
        type(self).chosen = (next(iter(PAGES[self.item.key])),)
        return await super().drive()

    async def drive(self):
        done = await super().drive() if self.pages else await self.first_page()
        if self.savers:
            await self.call('render_standby', enter=1)
            for name in self.savers:
                await self.send({'v': 1, 'op': 'saver', **SAVERS[name]})
                await asyncio.sleep(2.5)
                await self.render(f'saver-{name}', timeout=3)
            await self.call('render_standby', enter=0)
        return done


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='*', default=list(PAGES))
    parser.add_argument('--only', default='', help='pages by name, and savers as saver-<name>, by commas')
    parser.add_argument('--skip-build', action='store_true')
    parser.add_argument('--work', type=Path, default=run.REPO / '.esphome' / 'render' / 'build')
    args = parser.parse_args()
    chosen = tuple(filter(None, args.only.split(',')))
    run.BOOT_STATES = ()
    os.environ.setdefault('KEPT_PAGES_HOST', '1')
    os.environ.setdefault('PICTURES_HOST_BYTES', str(6 << 20))
    showcase.Showcase.folder = showcase.fetch()
    HOME.update(MORE)
    SHOWS.update(PICTURES)
    pictures = run.Pictures()
    for key in args.variants:
        build = host.Build(host.variant(key), tree=run.REPO, work=args.work, esphome=shlex.split(os.environ.get('ESPHOME', 'esphome')), defines=('HW_SPEAKER', 'HW_MICROPHONE'))
        started = time.monotonic()
        if not args.skip_build:
            ok, output = build.compile()
            if not ok:
                print(f'{key}: BUILD FAILED\n{output[-3000:]}', flush=True)
                continue
        showcase.staged((PAGES['jc8012p4a1'], PAGES['guition']))
        places.PAGES.update(PAGES)
        places.TITLES = TITLES
        Gallery.chosen = tuple(name for name in chosen if not name.startswith('saver-'))
        Gallery.pages = not chosen or bool(Gallery.chosen)
        rest = tuple(SAVERS) if key in ('jc8012p4a1', 'guition') else ()
        Gallery.savers = tuple(n for n in rest if not chosen or f'saver-{n}' in chosen)
        try:
            shot = Gallery(build, ROOT / 'out' / key / (f'only-{os.getpid()}' if chosen else ''), pictures, (1280, 720))
            print(f'{key}: {asyncio.run(shot.run())} {shot.warnings[:6]} {time.monotonic() - started:.0f} s', flush=True)
        except Exception as error:
            print(f'{key}: stopped: {type(error).__name__}: {error}', flush=True)


if __name__ == '__main__':
    main()
