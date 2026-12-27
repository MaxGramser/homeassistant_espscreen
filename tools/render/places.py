"""Render a page's console and widget column (docs/PAGES.md "The console and the widgets") with the real firmware on the
host, beside the same page as it is today.

    ESPHOME=<esphome> python tools/render/places.py guition jc8012p4a1 [--only console-2,widgets] [--film]

--film keeps what moves by itself as film-<page>.webp, one round of it. Shots land in .esphome/render/places/<variant>/. States are made up, shaped as Home Assistant reports them.
"""
import argparse
import asyncio
import math
import os
import shlex
import sys
import time
from datetime import timedelta
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run  # noqa: E402
import host  # noqa: E402
import send_layout  # noqa: E402
import page_delivery  # noqa: E402

NAMES = {(1, 1): 'single', (2, 1): 'wide', (1, 2): 'tall', (2, 2): 'square'}
DIM = {'supported_color_modes': ['brightness'], 'color_mode': 'brightness'}
TEMP = {'unit_of_measurement': '°C', 'device_class': 'temperature', 'state_class': 'measurement'}
CLIMATE = {'hvac_modes': ['off', 'heat', 'cool', 'auto'], 'min_temp': 16, 'max_temp': 30, 'target_temp_step': 0.5, 'supported_features': 385}
NOW = run.MOMENT
HOUSE = {
    'climate.airco': ('Airco', 'heat', {'current_temperature': 18.3, 'temperature': 20, 'hvac_action': 'heating', **CLIMATE}, {}),
    'climate.airco_uit': ('Airco', 'off', {'current_temperature': 18.3, 'temperature': 20, 'hvac_action': 'off', **CLIMATE}, {}),
    'climate.woonkamer': ('Verwarming', 'heat', {'current_temperature': 19.5, 'temperature': 21, 'hvac_action': 'heating', **CLIMATE}, {'icon': 'radiator'}),
    'vacuum.robot': ('Stofzuiger', 'docked', {'battery_level': 100, 'supported_features': 14204}, {}),
    'light.eettafel': ('Eettafel', 'on', {'brightness': 184, **DIM}, {'icon': 'lamp'}),
    'light.bank': ('Bank', 'off', DIM, {'icon': 'floor-lamp'}),
    'light.keuken': ('Keuken', 'on', {'brightness': 90, **DIM}, {'icon': 'light-recessed'}),
    'light.hal': ('Hal', 'on', {'brightness': 255, **DIM}, {'icon': 'lightbulb'}),
    'switch.bureau': ('Bureau', 'on', {}, {'icon': 'power-socket-eu'}),
    'switch.koffie': ('Koffie', 'off', {}, {'icon': 'coffee-maker'}),
    'media_player.sonos': ('Sonos', 'playing', {'volume_level': 0.32, 'media_title': 'Teardrop', 'media_artist': 'Massive Attack', 'supported_features': 21437}, {'icon': 'speaker'}),
    'cover.gordijn': ('Gordijn', 'open', {'current_position': 80, 'device_class': 'curtain', 'supported_features': 15}, {'icon': 'curtains'}),
    'lock.voordeur': ('Voordeur', 'locked', {}, {}),
    'lock.achterdeur': ('Achterdeur', 'unlocked', {}, {}),
    'vacuum.bezig': ('Stofzuiger', 'cleaning', {'battery_level': 64, 'supported_features': 14204}, {}),
    'todo.boodschappen': ('Boodschappen', '7', {'friendly_name': 'Boodschappen', 'supported_features': 127}, {}),
    'sensor.woonkamer': ('Woonkamer', '21.5', TEMP, {'icon': 'thermometer'}),
    'sensor.vermogen': ('Verbruik', '412', {'unit_of_measurement': 'W', 'device_class': 'power', 'state_class': 'measurement'}, {'icon': 'flash'}),
    'weather.buiten': ('Buiten', 'partlycloudy', {'temperature': 18.4, 'temperature_unit': '°C', 'humidity': 62}, {}),
    'calendar.familie': ('Agenda', 'off', {'friendly_name': 'Agenda', 'supported_features': 1}, {}),
    'screen.clock': ('', '', {}, {}),
    # What goes wrong in a real home: away, stuck, a long name, a kind that cannot do what its place asks.
    'climate.weg': ('Airco', 'unavailable', {}, {}),
    'vacuum.vast': ('Stofzuiger', 'error', {'battery_level': 8, 'supported_features': 14204}, {}),
    'lock.klem': ('Achterdeur', 'jammed', {}, {}),
    'light.lang': ('Eettafel en kookeiland achter', 'on', {'brightness': 184, **DIM}, {'icon': 'lamp'}),
    'climate.lang': ('Verwarming logeerkamer', 'heat', {'current_temperature': 19.5, 'temperature': 21.5, 'hvac_action': 'heating', **CLIMATE}, {}),
    'light.schakel': ('Berging', 'on', {'supported_color_modes': ['onoff'], 'color_mode': 'onoff'}, {}),
    'media_player.stil': ('Sonos', 'off', {'supported_features': 21437}, {'icon': 'speaker'}),
    'media_player.lang': ('Sonos', 'playing', {'volume_level': 1, 'media_title': 'The Rise and Fall of Ziggy Stardust and the Spiders from Mars', 'media_artist': 'David Bowie', 'supported_features': 21437}, {'icon': 'speaker'}),
    'sensor.weg': ('Buiten', 'unavailable', TEMP, {}),
    'sensor.tekst': ('Afvalkalender', 'Papier en karton morgen buiten zetten', {}, {}),
    'calendar.weg': ('Agenda', 'unavailable', {'friendly_name': 'Agenda', 'supported_features': 1}, {}),
    'weather.weg': ('Buiten', 'unavailable', {}, {}),
}


def button(name, icon, script, **more):
    return ('screen.button', name, {'icon': icon, 'button': {'tap': {'action': 'script.turn_on', 'target': f'script.{script}'}, **more}})


BED, MORGEN = button('Naar bed', 'bed', 'bed', color='blue'), button('Goede morgen', 'white-balance-sunny', 'morgen', color='deep-orange')
KORT, LANG = button('Kort weg', 'exit-to-app', 'kort', color='amber'), button('Lang weg', 'briefcase', 'lang', color='orange')
FILM = button('Film', 'movie-open', 'film', color='deep-orange')
ALLES = button('Alles uit', 'power', 'uit')

# name: (columns, rows), the places (kind, column, row, columns, rows), the tiles (entity or button, column, row, columns, rows[, options])
PAIR = [(BED, 0, 2), (MORGEN, 1, 2), (KORT, 0, 3), (LANG, 1, 3)]
SMALL = {
    'nu': ((2, 3), [], [(BED, 0, 0), (MORGEN, 1, 0), ('climate.airco', 0, 1), ('vacuum.robot', 1, 1), (KORT, 0, 2), (LANG, 1, 2)]),
    'console-2': ((2, 4), [('console', 0, 0, 2, 2)], [('climate.airco', 0, 0), ('vacuum.robot', 1, 0)] + PAIR),
    'console-slot': ((2, 4), [('console', 0, 0, 2, 2)], [('lock.voordeur', 0, 0), ('cover.gordijn', 1, 0)] + PAIR),
    'console-open': ((2, 4), [('console', 0, 0, 2, 2)], [('climate.airco_uit', 0, 0), ('lock.achterdeur', 1, 0)] + PAIR),
    'console-werk': ((2, 4), [('console', 0, 0, 2, 2)], [('vacuum.bezig', 0, 0), ('media_player.sonos', 1, 0)] + PAIR),
    'console-licht': ((2, 4), [('console', 0, 0, 2, 2)], [('light.eettafel', 0, 0), ('climate.airco', 1, 0),
                      ('light.keuken', 0, 2), ('switch.bureau', 1, 2), ('lock.voordeur', 0, 3), (ALLES, 1, 3)]),
    'console-1': ((2, 4), [('console', 0, 0, 2, 2)], [('light.eettafel', 0, 0), ('light.bank', 0, 2), ('light.hal', 1, 2), (FILM, 0, 3), (ALLES, 1, 3)]),
    'console-3rijen': ((2, 3), [('console', 0, 0, 2, 2)], [('climate.airco', 0, 0), ('vacuum.robot', 1, 0), (BED, 0, 2), (MORGEN, 1, 2)]),
    'tiles': ((2, 3), [], [('light.eettafel', 0, 0), ('light.bank', 1, 0), ('switch.bureau', 0, 1), (FILM, 1, 1), ('climate.airco', 0, 2), ('cover.gordijn', 1, 2)]),
    'tiles-2': ((2, 3), [], [('light.keuken', 0, 0), ('light.hal', 1, 0), ('vacuum.bezig', 0, 1), ('sensor.vermogen', 1, 1), (BED, 0, 2), (MORGEN, 1, 2)]),
}
TOP = [('console', 0, 0, 2, 2)]
SLIDER, KEYS = {'inline': 'slider'}, {'controls': 'volume_playback'}
# Pages nobody should make and somebody will.
SMALL |= {
    'fout-vol': ((2, 4), TOP, [('climate.airco', 0, 0), ('light.eettafel', 1, 0), ('light.lang', 0, 2, 2, 1, SLIDER), ('media_player.lang', 0, 3, 2, 1, KEYS)]),
    'fout-klein': ((2, 4), TOP, [('climate.airco', 0, 0), ('light.eettafel', 1, 0), ('light.lang', 0, 2, 1, 1, SLIDER), ('climate.lang', 1, 2),
                   ('media_player.lang', 0, 3, 1, 1, KEYS), ('sensor.woonkamer', 1, 3, 1, 1, {'display': 'graph'})]),
    'fout-groot': ((2, 4), TOP, [('climate.airco', 0, 0), ('light.eettafel', 1, 0), ('media_player.lang', 0, 2, 2, 2, KEYS)]),
    'fout-weg': ((2, 4), TOP, [('climate.weg', 0, 0), ('vacuum.vast', 1, 0)] + PAIR),
    'fout-kan-niet': ((2, 4), TOP, [('light.schakel', 0, 0), ('media_player.stil', 1, 0)] + PAIR),
    'fout-namen': ((2, 4), TOP, [('climate.lang', 0, 0), ('media_player.lang', 1, 0), ('light.lang', 0, 2), ('lock.klem', 1, 2)]),
    'fout-soort': ((2, 4), TOP, [('sensor.woonkamer', 0, 0), (BED, 1, 0), ('light.bank', 0, 2)]),
    'fout-leeg': ((2, 4), TOP, [('light.bank', 0, 2)]),
    'fout-drie': ((3, 4), [('console', 0, 0, 3, 2)], [('climate.airco', 0, 0), ('light.eettafel', 1, 0), ('vacuum.bezig', 2, 0), ('light.bank', 0, 2), ('light.hal', 1, 2), ('switch.bureau', 2, 2)]),
}
REST = [('light.eettafel', 2, 0), ('light.bank', 3, 0), ('switch.bureau', 4, 0), ('lock.voordeur', 5, 0),
        ('climate.woonkamer', 2, 1, 2, 1), ('cover.gordijn', 4, 1, 2, 1), ('media_player.sonos', 2, 2, 2, 2),
        (FILM, 4, 2), (BED, 5, 2), ('light.keuken', 4, 3), ('light.hal', 5, 3),
        ('vacuum.robot', 2, 4), ('switch.koffie', 3, 4), ('sensor.vermogen', 4, 4), (ALLES, 5, 4)]
CLOCK, ROOM = ('screen.clock', 0, 0, 2, 1), ('sensor.woonkamer', 0, 4, 2, 1)
COLUMN = [('widgets', 0, 0, 2, 5)]
FOUR = [('climate.woonkamer', 0, 0), ('light.eettafel', 1, 0), ('media_player.sonos', 2, 0), ('vacuum.bezig', 3, 0)]
# The same home on a 10.1 inch glass, with a console, a column, both or neither.
BESIDE = [CLOCK, ('weather.buiten', 0, 1, 2, 2), ('calendar.familie', 0, 3, 2, 2)]
UNDER = [('light.bank', 2, 2), ('light.keuken', 3, 2), ('light.hal', 4, 2), ('switch.bureau', 5, 2), ('cover.gordijn', 2, 3, 2, 1),
         ('lock.voordeur', 4, 3), ('switch.koffie', 5, 3), (FILM, 2, 4), (BED, 3, 4), (MORGEN, 4, 4), (ALLES, 5, 4)]
OWN = [('climate.woonkamer', 2, 0, 2, 1), ('light.eettafel', 4, 0), ('vacuum.bezig', 5, 0), ('media_player.sonos', 2, 1, 2, 2),
       ('light.bank', 4, 1), ('light.keuken', 5, 1), ('light.hal', 4, 2), ('switch.bureau', 5, 2), ('cover.gordijn', 2, 3, 2, 1),
       ('lock.voordeur', 4, 3), ('switch.koffie', 5, 3), (FILM, 2, 4), (BED, 3, 4), (MORGEN, 4, 4), (ALLES, 5, 4)]


def both(n):
    return ((6, 5), [('widgets', 0, 0, 2, 5), ('console', 2, 0, 4, 2)], BESIDE + [(what, 2 + c, r) for what, c, r in FOUR[:n]] + UNDER)


LARGE = {
    'widgets': ((6, 5), COLUMN, [CLOCK, ('weather.buiten', 0, 1, 2, 2), ('calendar.familie', 0, 3, 2, 1), ROOM] + REST),
    'widgets-agenda': ((6, 5), COLUMN, [CLOCK, ('weather.buiten', 0, 1, 2, 1), ('calendar.familie', 0, 2, 2, 3)] + REST),
    'widgets-lijst': ((6, 5), COLUMN, [CLOCK, ('calendar.familie', 0, 1, 2, 2), ('todo.boodschappen', 0, 3, 2, 2)] + REST),
    'console': ((6, 5), [('console', 0, 0, 6, 2)], FOUR + [
                ('weather.buiten', 0, 2, 2, 1, {'display': 'forecast'}), ('sensor.woonkamer', 0, 3, 2, 1, {'display': 'graph'}), ('sensor.vermogen', 0, 4), ('lock.achterdeur', 1, 4)] + UNDER),
    'samen': both(4),
    'samen-3': both(3),
    'samen-2': both(2),
    'samen-1': both(1),
    'kolom': ((6, 5), COLUMN, BESIDE + OWN),
    # Every piece on its own, for a picture that puts them together (the editor's study).
    'stuk-tegels': ((6, 5), [], [(what, n % 6, n // 6) for n, what in enumerate((
        'light.eettafel', 'light.bank', 'light.keuken', 'light.hal', 'switch.bureau', 'switch.koffie', 'lock.voordeur', 'lock.achterdeur',
        'cover.gordijn', 'climate.woonkamer', 'vacuum.bezig', 'media_player.sonos', 'sensor.vermogen', 'sensor.woonkamer', 'weather.buiten',
        'calendar.familie', 'todo.boodschappen', 'screen.clock', FILM, BED, MORGEN, ALLES))]),
    'stuk-ring-b': ((6, 5), [('widgets', 0, 0, 2, 5), ('console', 2, 0, 4, 2)], [CLOCK, ('weather.buiten', 0, 1, 2, 3), ('sensor.vermogen', 0, 4, 2, 1),
        ('lock.voordeur', 2, 0), ('lock.achterdeur', 3, 0), ('cover.gordijn', 4, 0), ('light.keuken', 5, 0)] + UNDER),
    'stuk-ring-c': ((6, 5), [('widgets', 0, 0, 2, 5), ('console', 2, 0, 4, 2)], [('weather.buiten', 0, 0, 2, 1), ('calendar.familie', 0, 1, 2, 1), ('sensor.woonkamer', 0, 2, 2, 1), ('todo.boodschappen', 0, 3, 2, 2),
        ('light.bank', 2, 0), ('light.hal', 3, 0), ('vacuum.robot', 4, 0), ('climate.airco_uit', 5, 0)] + UNDER),
    'stuk-w': ((6, 5), COLUMN, [('calendar.familie', 0, 0, 2, 3), ('todo.boodschappen', 0, 3, 2, 1), CLOCK[:1] + (0, 4, 2, 1)] + OWN),
    'geen': ((6, 5), [], [('weather.buiten', 0, 0, 2, 1, {'display': 'forecast'}), ('sensor.woonkamer', 0, 1, 2, 1, {'display': 'graph'}), ('calendar.familie', 0, 2, 2, 3)] + OWN),
}
LARGE |= {
    'fout-weg': ((6, 5), COLUMN, [CLOCK, ('weather.weg', 0, 1, 2, 1), ('calendar.weg', 0, 2, 2, 1), ('sensor.weg', 0, 3, 2, 1), ('sensor.tekst', 0, 4, 2, 1)] + REST),
    'fout-soort': ((6, 5), COLUMN, [('light.eettafel', 0, 0, 2, 1), ('climate.woonkamer', 0, 1, 2, 1), ('media_player.lang', 0, 2, 2, 2)] + REST[1:]),
    'fout-klok': ((6, 5), COLUMN, [('screen.clock', 0, 0, 2, 5)] + REST),
    'fout-half': ((6, 5), COLUMN, [CLOCK, ('sensor.tekst', 0, 1, 2, 1)] + REST[:4]),
}
MIDDLE = {
    'widgets': ((5, 4), [('widgets', 0, 0, 2, 4)], [CLOCK, ('weather.buiten', 0, 1, 2, 2), ('calendar.familie', 0, 3, 2, 1),
                ('light.eettafel', 2, 0), ('light.bank', 3, 0), ('lock.voordeur', 4, 0), ('climate.woonkamer', 2, 1, 2, 1), ('switch.bureau', 4, 1),
                ('media_player.sonos', 2, 2, 2, 2), (FILM, 4, 2), (BED, 4, 3)]),
    'console': ((5, 4), [('console', 0, 0, 5, 2)], FOUR + [('light.bank', 0, 2), ('light.keuken', 1, 2), ('light.hal', 2, 2), ('switch.bureau', 3, 2), ('switch.koffie', 4, 2),
                ('weather.buiten', 0, 3, 2, 1, {'display': 'forecast'}), (FILM, 2, 3), (BED, 3, 3), (ALLES, 4, 3)]),
    'samen': ((5, 4), [('widgets', 0, 0, 2, 4), ('console', 2, 0, 3, 2)], [CLOCK, ('weather.buiten', 0, 1, 2, 2), ('calendar.familie', 0, 3, 2, 1),
                ('climate.woonkamer', 2, 0), ('light.eettafel', 3, 0), ('vacuum.bezig', 4, 0), ('light.bank', 2, 2), ('lock.voordeur', 3, 2), ('switch.bureau', 4, 2),
                (FILM, 2, 3), (BED, 3, 3), (ALLES, 4, 3)]),
}
STANDING = {
    'console': ((2, 6), [('console', 0, 0, 2, 2)], [('light.eettafel', 0, 0), ('light.bank', 0, 2), ('light.keuken', 1, 2),
                ('cover.gordijn', 0, 3, 2, 1), ('lock.voordeur', 0, 4), ('switch.bureau', 1, 4), (BED, 0, 5), (MORGEN, 1, 5)]),
}
LYING = {
    'console': ((3, 4), [('console', 0, 0, 3, 2)], [('climate.airco', 0, 0), ('light.eettafel', 1, 0), ('vacuum.bezig', 2, 0), ('light.bank', 0, 2), ('light.keuken', 1, 2),
                ('lock.voordeur', 2, 2), ('switch.bureau', 0, 3), (BED, 1, 3), (MORGEN, 2, 3)]),
}
TALL = {
    'console': ((4, 7), [('console', 0, 0, 4, 2)], FOUR + [('light.bank', 0, 2), ('light.keuken', 1, 2), ('light.hal', 2, 2), ('switch.bureau', 3, 2),
                ('cover.gordijn', 0, 3, 2, 1), ('lock.voordeur', 2, 3), ('switch.koffie', 3, 3), ('weather.buiten', 0, 4, 2, 2, {'display': 'forecast'}), ('calendar.familie', 2, 4, 2, 2),
                (FILM, 0, 6), (BED, 1, 6), (MORGEN, 2, 6), (ALLES, 3, 6)]),
}
# What moves is filmed: the pages, and the part of the glass (left, top, right, bottom, of 1).
FILMS = {'guition': ('console-werk', 'console-2'), 'jc8012p4a1': ('samen',)}
PAGES = {'guition': SMALL, 'jc8012p4a1': LARGE, 'waveshare7': MIDDLE, 'waveshare43-portrait': STANDING, 'waveshare43': LYING, 'jc8012p4a1-portrait': TALL}
SHOPPING = ['Havermelk', 'Bananen', 'Koffiebonen', 'Tomaten', 'Olijfolie', 'Brood', 'Eieren']


def record_of(spec):
    (columns, rows), places, tiles = spec
    listed = []
    for what, c, r, *more in tiles:
        w, h = more[:2] if len(more) > 1 else (1, 1)
        entity, name, options = what if isinstance(what, tuple) else (what, HOUSE[what][0], HOUSE[what][3])
        listed.append(dict(entity=entity, name=name, slot=r * columns + c,
                           options={**options, **(more[2] if len(more) > 2 else {}), 'size': NAMES.get((w, h), f'{w}x{h}')}))
    record = send_layout.migrate_legacy(dict(title='Thuis', tiles=listed), send_layout.Grid(columns, rows))
    record['sourceGrid'] = {'columns': columns, 'rows': rows}
    if places:
        record['layout']['pages'][0]['sections'] = [
            {'id': f'5ec7{n:012x}', 'title': kind, 'placement': {'column': c, 'row': r, 'columns': w, 'rows': h}}
            for n, (kind, c, r, w, h) in enumerate(places)]
    return record


def wire(page, sums=None):
    """The places as the page's message carries them: a section's fields, its options 4 (console) or 8 (widgets)."""
    return [[p['column'], p['row'], p['columns'], p['rows'], '', '', '', {'console': 4, 'widgets': 8}[s['title']]]
            for s in page.get('sections') or [] for p in (s['placement'],)]


page_delivery.section_wire = wire


def dutch(original):
    def core(tree):
        text = original(tree)
        assert '  LANGUAGE: "en"\n' in text
        return text.replace('  LANGUAGE: "en"\n', '  LANGUAGE: "nl"\n', 1)
    return core


def events():
    def at(day, hour, minute, length, what, where=''):
        start = NOW.replace(hour=hour, minute=minute, second=0) + timedelta(days=day)
        return {'start': start.isoformat(), 'end': (start + timedelta(minutes=length)).isoformat(), 'summary': what, 'description': '', 'location': where}
    return [at(0, 11, 30, 45, 'Tandarts'), at(0, 15, 0, 60, 'Zwemles', 'Sportbad'), at(0, 19, 30, 120, 'Eten met Eva'),
            at(1, 9, 0, 60, 'Oudergesprek'), at(1, 14, 0, 30, 'Pakket ophalen'), at(2, 10, 0, 90, 'Kapper')]


class Places(run.Run):
    chosen, touch, film = (), False, False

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
        await self.call('render_time', epoch=int(NOW.timestamp()))
        self.sender = send_layout.api_sender(self.client, services)
        states = {entity: {'state': state, 'attributes': attributes} for entity, (_, state, attributes, _) in HOUSE.items()}
        region = dict(keepalive=120, clock_24h=True, numbers='comma', group_min=1, percent_space=False)
        from core import extras
        import calendar_feed
        import todo_feed
        shots = 0
        for name, spec in PAGES[self.item.key].items():
            if self.chosen and name not in self.chosen:
                continue
            record = record_of(spec)
            grid = send_layout.Grid(*spec[0])
            tiles = send_layout.compile_tiles(record['layout'], grid)
            values = []
            for i, tile in enumerate(tiles):
                entity = tile['entity']
                sky = entity.startswith('weather.')
                extra = extras(tile, states, send_layout.demo_forecast(NOW) if sky else None, None,
                               send_layout.demo_hourly(NOW) if sky else None, now=NOW, week=True) or {}
                if entity.startswith('calendar.'):
                    extra = {**extra, 'cal': calendar_feed.card(tile, {entity: events()}, states, {}, NOW.tzinfo, NOW)}
                if entity.startswith('todo.'):
                    items = [{'uid': f's{n}', 'summary': what, 'status': 'needs_action', 'due': None} for n, what in enumerate(SHOPPING)]
                    numbers = todo_feed.Numbers()
                    numbers.update(entity, items)
                    extra = {**extra, 'todo': todo_feed.card(tile, items, numbers.of(entity), 127, NOW.tzinfo, NOW)}
                message = send_layout.state_message(i, tile, states, extra, week=True)
                if entity.startswith('sensor.'):
                    message['history'] = {'hours': 24, 'values': [round(20 + 1.6 * math.sin((k - 9) / 24 * 2 * math.pi) + 0.3 * math.sin(k * 1.7), 2) for k in range(24)]}
                values.append(message)
            clock = [] if any(p[0] == 'widgets' for p in spec[1]) else [{'k': 'clock'}]
            await self.sender.synchronize(self.inbox.object_id, record, region, values, [clock], sums=[['' for _ in spec[1]]])
            for look in ('light', 'dark'):
                self.client.switch_command(dark.key, look == 'dark')
                await asyncio.sleep(1.0)
                await self.call('render_page', page=0)
                await self.page_done(0)
                await asyncio.sleep(1.0)
                await self.render(f'{name}-{look}', timeout=6)
                shots += 1
                if self.film and look == 'light' and name in FILMS.get(self.item.key, ()):
                    await self.record(name)
            self.client.switch_command(dark.key, False)
            await asyncio.sleep(0.5)
        if self.touch:
            shots += await self.fingers(region, states)
        return 1, shots

    async def record(self, name, seconds=2.4):
        """One round of what moves, snapshots as fast as the host takes them."""
        frames, clock = [], time.monotonic()
        while time.monotonic() - clock < seconds:
            image = await self.snapshot(self.out / '_frame.ppm')
            frames.append((time.monotonic() - clock, image))
        (self.out / '_frame.ppm').unlink(missing_ok=True)
        lengths = [max(20, int(1000 * (b[0] - a[0]))) for a, b in zip(frames, frames[1:])] + [60]
        frames[0][1].save(self.out / f'film-{name}.webp', save_all=True, append_images=[f for _, f in frames[1:]], duration=lengths, loop=0, quality=88, method=4)
        print(f'  film {name}: {len(frames)} shots in {seconds} s', flush=True)

    async def fingers(self, region, states):
        """What a finger does on the console: turning the ring sets the value, a tap and a hold are the tile's own."""
        record = record_of(PAGES[self.item.key]['console-licht' if self.item.board == 'guition' else 'console'])
        grid = send_layout.Grid(*(record['sourceGrid'][k] for k in ('columns', 'rows')))
        tiles = send_layout.compile_tiles(record['layout'], grid)
        values = [send_layout.state_message(i, t, states, {}, week=True) for i, t in enumerate(tiles)]
        await self.sender.synchronize(self.inbox.object_id, record, region, values, [[{'k': 'clock'}]], sums=[['']])
        calls = []
        self.client.subscribe_service_calls(calls.append)
        await self.call('render_page', page=0)
        await self.page_done(0)
        await asyncio.sleep(1.0)

        async def middle(entity):
            index = next(i for i, t in enumerate(tiles) if t['entity'] == entity)
            start = len(self.lines)
            await self.call('render_tile_center', index=index)
            line = await self.until(lambda text: f'tile_center index={index} ' in text, 10, 'render_tile_center', start)
            return tuple(int(part.split('=')[1]) for part in line.split()[-2:])

        def said(since):
            return [f'{c.service} {dict(c.data)}' for c in calls[since:] if not c.is_event]

        light = await middle('light.eettafel')
        # The ring stands above the middle of its card; found on the glass by its colour, right of the middle.
        await self.render('touch-before')
        from PIL import Image
        glass = Image.open(self.out / 'touch-before.png').convert('RGB')
        lit = [(x, y) for y in range(light[1] - glass.height // 4, light[1] + glass.height // 4) for x in range(light[0] - glass.width // 6, light[0] + glass.width // 6)
               if 0 <= y < glass.height and glass.getpixel((x, y))[0] > 230 and glass.getpixel((x, y))[2] < 60]
        left, top = min(x for x, _ in lit), min(y for _, y in lit)
        radius, cx = light[0] - left, light[0]
        cy, reach = top + radius, radius - 5
        points = [(round(cx + reach * math.cos(math.radians(a))), round(cy + reach * math.sin(math.radians(a)))) for a in range(-40, -92, -4)]
        since = len(calls)
        await self.finger(points, step=0.03)
        await self.render('touch-turned')
        await asyncio.sleep(0.5)
        print('  turned to the top:', said(since), flush=True)
        since = len(calls)
        await self.finger([(cx, cy), (cx, cy)], rest=0.05)
        await asyncio.sleep(1)
        print('  tapped:', said(since), flush=True)
        since = len(calls)
        await self.finger([(cx, cy), (cx, cy)], rest=1.2)
        await asyncio.sleep(1)
        await self.render('touch-held')
        print('  held:', said(since) or 'no action, see touch-held.png', flush=True)
        return 3


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='+')
    parser.add_argument('--only', default='')
    parser.add_argument('--touch', action='store_true')
    parser.add_argument('--film', action='store_true')
    args = parser.parse_args()
    host.host_core = dutch(host.host_core)
    Places.chosen = tuple(filter(None, args.only.split(',')))
    Places.touch, Places.film = args.touch, args.film
    out = run.REPO / '.esphome' / 'render' / 'places'
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures, failed = run.Pictures(), False
    for key in args.variants:
        build = host.Build(host.variant(key), tree=run.REPO, work=run.REPO / '.esphome' / 'render' / f'places-{key}', esphome=esphome)
        started = time.monotonic()
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED', *[line for line in output.splitlines() if 'error:' in line][:20], sep='\n', flush=True)
            failed = True
            continue
        shot = Places(build, out / key, pictures, (1280, 800))
        try:
            summary = asyncio.run(shot.run())
        except Exception as error:
            import traceback
            traceback.print_exc()
            summary, failed = f'stopped: {type(error).__name__}: {error}', True
        print(f'{key}: {summary} shots ({time.monotonic() - started:.0f} s) {shot.warnings}', flush=True)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
