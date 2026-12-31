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
import fake_robot  # noqa: E402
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
    'climate.half': ('Airco', 'cool', {'current_temperature': 23.5, 'temperature': 20.5, 'hvac_action': 'cooling', **CLIMATE}, {}),
    'climate.airco_uit': ('Airco', 'off', {'current_temperature': 18.3, 'temperature': 20, 'hvac_action': 'off', **CLIMATE}, {}),
    'climate.woonkamer': ('Verwarming', 'heat', {'current_temperature': 19.5, 'temperature': 21, 'hvac_action': 'heating', **CLIMATE}, {'icon': 'radiator'}),
    'vacuum.robot': ('Stofzuiger', 'docked', {'battery_level': 100, 'supported_features': 14204}, {}),
    'light.eettafel': ('Eettafel', 'on', {'brightness': 184, **DIM}, {'icon': 'lamp'}),
    'light.bank': ('Bank', 'off', DIM, {'icon': 'floor-lamp'}),
    'light.keuken': ('Keuken', 'on', {'brightness': 90, **DIM}, {'icon': 'light-recessed'}),
    'light.hal': ('Hal', 'on', {'brightness': 255, **DIM}, {'icon': 'lightbulb'}),
    'switch.bureau': ('Bureau', 'on', {}, {'icon': 'power-socket-eu'}),
    'switch.koffie': ('Koffie', 'off', {}, {'icon': 'coffee-maker'}),
    'media_player.sonos': ('Sonos', 'playing', {'volume_level': 0.32, 'media_title': 'Teardrop', 'media_artist': 'Massive Attack', 'entity_picture': '/api/media_player_proxy/media_player.sonos?cache=1', 'supported_features': 21437}, {'icon': 'speaker'}),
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
    # What a robot asks for (ASKS): water, a whole dock, and one that cleans on.
    'vacuum.water': ('Stofzuiger', 'docked', {'battery_level': 100, 'supported_features': 14204}, {}),
    'vacuum.vuil': ('Robot', 'docked', {'battery_level': 64, 'supported_features': 14204}, {}),
    'vacuum.dock': ('Robot beneden', 'docked', {'battery_level': 64, 'supported_features': 14204}, {}),
    'vacuum.werkt': ('Robot', 'cleaning', {'battery_level': 64, 'supported_features': 14204}, {}),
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

ASKS = {'vacuum.water': fake_robot.plain(), 'vacuum.dock': fake_robot.docked(), 'vacuum.werkt': fake_robot.plain('cleaning'),
        'vacuum.vuil': fake_robot.docked(clean=False), 'vacuum.vast': fake_robot.plain('error', 'robot_trapped')}


def asks(entity):
    """What the robot of ASKS asks for, by the app's own rules and in Dutch."""
    import i18n
    import vacuum_notices
    token = i18n.SCREEN.set({**(i18n.SCREEN.get() or {}), 'language': 'nl'})
    try:
        return {'nt': vacuum_notices.payload('vacuum.robot', *ASKS[entity], room='Keuken')}
    finally:
        i18n.SCREEN.reset(token)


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
    'console-half': ((2, 4), [('console', 0, 0, 2, 2)], [('climate.half', 0, 0), ('media_player.sonos', 1, 0)] + PAIR),
    'wit-1': ((2, 4), [('light', 0, 0, 2, 2)], [('climate.airco', 0, 0), ('vacuum.robot', 1, 0)] + PAIR),
    'wit-2': ((2, 4), [('light', 0, 0, 2, 2)], [('climate.half', 0, 0), ('media_player.sonos', 1, 0)] + PAIR),
    'console-1': ((2, 4), [('console', 0, 0, 2, 2)], [('light.eettafel', 0, 0), ('light.bank', 0, 2), ('light.hal', 1, 2), (FILM, 0, 3), (ALLES, 1, 3)]),
    'melding': ((2, 4), [('console', 0, 0, 2, 2)], [('vacuum.water', 0, 0), ('vacuum.vast', 1, 0)] + PAIR),
    'melding-lang': ((2, 4), [('console', 0, 0, 2, 2)], [('climate.lang', 0, 0), ('vacuum.vuil', 1, 0)] + PAIR),
    'melding-licht': ((2, 4), [('light', 0, 0, 2, 2)], [('vacuum.werkt', 0, 0), ('vacuum.dock', 1, 0)] + PAIR),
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
    'melding': ((6, 5), [('console', 0, 0, 6, 2)], [('vacuum.water', 0, 0), ('vacuum.dock', 1, 0), ('vacuum.werkt', 2, 0), ('vacuum.vast', 3, 0)] + UNDER),
    'widgets': ((6, 5), COLUMN, [CLOCK, ('weather.buiten', 0, 1, 2, 2), ('calendar.familie', 0, 3, 2, 1), ROOM] + REST),
    'widgets-agenda': ((6, 5), COLUMN, [CLOCK, ('weather.buiten', 0, 1, 2, 1), ('calendar.familie', 0, 2, 2, 3)] + REST),
    'widgets-lijst': ((6, 5), COLUMN, [CLOCK, ('calendar.familie', 0, 1, 2, 2), ('todo.boodschappen', 0, 3, 2, 2)] + REST),
    'console': ((6, 5), [('console', 0, 0, 6, 2)], FOUR + [
                ('weather.buiten', 0, 2, 2, 1, {'display': 'forecast'}), ('sensor.woonkamer', 0, 3, 2, 1, {'display': 'graph'}), ('sensor.vermogen', 0, 4), ('lock.achterdeur', 1, 4)] + UNDER),
    'samen': both(4),
    'samen-wit': (both(4)[0], [('widgets', 0, 0, 2, 5), ('light', 2, 0, 4, 2)], both(4)[2]),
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
# A clock and the weather in a look of their own in the column: no card behind any of them.
def look(what, row, rows, display):
    return (what, 0, row, 2, rows, {'display': display})


def looks(rows, *shown):
    return ((6, rows), [('widgets', 0, 0, 2, rows)], [look(*one) for one in shown] + [t for t in OWN if t[2] + (t[4] if len(t) > 4 else 1) <= rows])


SEEN = 'screen.clock', 'weather.buiten'
LARGE |= {
    'eigen-1': looks(5, (SEEN[0], 0, 2, 'words'), (SEEN[1], 2, 2, 'forecast'), (SEEN[0], 4, 1, 'words')),
    'eigen-2': looks(5, (SEEN[0], 0, 2, 'analog'), (SEEN[1], 2, 1, 'forecast'), (SEEN[1], 3, 2, 'hourly')),
    'eigen-3': looks(5, (SEEN[0], 0, 1, 'fan'), (SEEN[0], 1, 1, 'flip'), (SEEN[0], 2, 1, 'stack'), (SEEN[0], 3, 1, 'corner'), (SEEN[1], 4, 1, 'hourly')),
    'eigen-4': looks(5, (SEEN[0], 0, 1, 'dial'), (SEEN[0], 1, 1, 'ring'), (SEEN[0], 2, 1, 'sun'), (SEEN[0], 3, 1, 'wander'), (SEEN[0], 4, 1, 'onedot')),
    'eigen-5': looks(5, (SEEN[0], 0, 2, 'fan'), (SEEN[0], 2, 2, 'flip'), (SEEN[1], 4, 1, 'sky')),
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
# With --plugin: a plugin's widget in the column, between Tessera's own.
NEWS = 'plugin:nos_news.headlines'
HOUSE[NEWS] = ('', '', {}, {})
PLUGGED = {
    'nieuws': ((6, 5), COLUMN, [CLOCK, ('weather.buiten', 0, 1, 2, 1), (NEWS, 0, 2, 2, 3)] + OWN),
    'nieuws-klein': ((6, 5), [('widgets', 0, 0, 2, 5), ('console', 2, 0, 4, 2)], [CLOCK, ('weather.buiten', 0, 1, 2, 2),
                     (NEWS, 0, 3, 2, 2)] + [(what, 2 + c, r) for what, c, r in FOUR] + UNDER),
    'nieuws-alleen': ((6, 5), COLUMN, [(NEWS, 0, 0, 2, 5)] + OWN),
}
PLUGGED7 = {
    'nieuws': ((5, 4), [('widgets', 0, 0, 2, 4)], [CLOCK, (NEWS, 0, 1, 2, 3)] + MIDDLE['widgets'][2][3:]),
    'nieuws-klein': ((5, 4), [('widgets', 0, 0, 2, 4)], [CLOCK, ('weather.buiten', 0, 1, 2, 1), (NEWS, 0, 2, 2, 2)] + MIDDLE['widgets'][2][3:]),
    'nieuws-alleen': ((5, 4), [('widgets', 0, 0, 2, 4)], [(NEWS, 0, 0, 2, 4)] + MIDDLE['widgets'][2][3:]),
}
# No glass this narrow is offered a column; here it shows the article with everything under each other.
PLUGGED_TALL = {'nieuws': ((4, 7), [('widgets', 0, 0, 2, 7)], [CLOCK, (NEWS, 0, 1, 2, 6), ('light.bank', 2, 0), ('light.keuken', 3, 0)])}
PAGES = {'guition': SMALL, 'jc8012p4a1': LARGE, 'waveshare7': MIDDLE, 'waveshare43-portrait': STANDING, 'waveshare43': LYING, 'jc8012p4a1-portrait': TALL}
SHOPPING = ['Havermelk', 'Bananen', 'Koffiebonen', 'Tomaten', 'Olijfolie', 'Brood', 'Eieren']


# A page's title and how its numbers are written; showcase.py sets both for its English home.
TITLE, NUMBERS = 'Thuis', 'comma'
# The title of one page, by its name, where it is not TITLE.
TITLES = {}


def record_of(spec, title=None):
    (columns, rows), places, tiles = spec
    listed = []
    for what, c, r, *more in tiles:
        w, h = more[:2] if len(more) > 1 else (1, 1)
        entity, name, options = what if isinstance(what, tuple) else (what, HOUSE[what][0], HOUSE[what][3])
        listed.append(dict(entity=entity, name=name, slot=r * columns + c,
                           options={**options, **(more[2] if len(more) > 2 else {}), 'size': NAMES.get((w, h), f'{w}x{h}')}))
    record = send_layout.migrate_legacy(dict(title=title or TITLE, tiles=listed), send_layout.Grid(columns, rows))
    record['sourceGrid'] = {'columns': columns, 'rows': rows}
    if places:
        record['layout']['pages'][0]['sections'] = [
            {'id': f'5ec7{n:012x}', 'place': 'widgets' if kind == 'widgets' else 'console', **({'light': True} if kind == 'light' else {}), 'placement': {'column': c, 'row': r, 'columns': w, 'rows': h}}
            for n, (kind, c, r, w, h) in enumerate(places)]
    return record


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


def cover():
    """An album's cover, drawn: a night sky with a low sun, bright and dark beside each other."""
    from io import BytesIO
    from PIL import Image, ImageDraw
    image = Image.new('RGB', (600, 600))
    draw = ImageDraw.Draw(image)
    for y in range(600):
        t = y / 600
        draw.line([(0, y), (600, y)], fill=(int(40 + 215 * t), int(30 + 110 * t * t), int(110 - 30 * t)))
    draw.ellipse([170, 260, 430, 520], fill=(255, 226, 150))
    draw.polygon([(0, 600), (0, 430), (190, 330), (330, 480), (470, 390), (600, 470), (600, 600)], fill=(24, 20, 52))
    out = BytesIO()
    image.save(out, 'PNG')
    return out.getvalue()


class Feed:
    """A plugin's news feed answered as the app answers it: the manifest's own fetches over a feed kept in a file, and the
    photos beside it (<folder>/feed.xml, <folder>/img/<sha1 of the address, 12>.webp)."""

    def __init__(self, plugin, folder):
        import yaml
        import plugin_feed
        import plugin_manifest
        import importlib.util
        # By its file: the package around it needs the app's web server.
        spec = importlib.util.spec_from_file_location('plugin_sizes', run.REPO / 'screen_manager' / 'app' / 'plugins' / 'sizes.py')
        self.sizes = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.sizes)
        self.folder = Path(folder)
        manifest = yaml.safe_load((Path(plugin) / 'tessera-plugin.yaml').read_text())
        self.manifest = plugin_manifest.check(manifest)
        self.data = plugin_feed.parse((self.folder / 'feed.xml').read_bytes())

    def answer(self, fetch, values=None):
        import plugin_fetch
        spec = next(f for f in self.manifest['fetch'] if f['id'] == fetch)
        found = plugin_fetch.apply_map(spec['map'], self.data, values or {}, zone=NOW.tzinfo)
        # The feed's own hours, seen from the render's clock: its newest story came twelve minutes ago.
        times = [item['at'] for item in found.get('items', []) if item.get('at')]
        for item in found.get('items', []):
            if item.get('at'):
                item['at'] += int(NOW.timestamp()) - 720 - max(times)
        return found

    def photo(self, url):
        import hashlib
        file = self.folder / 'img' / f'{hashlib.sha1(url.encode()).hexdigest()[:12]}.webp'
        return file.read_bytes() if file.exists() else None


class Places(run.Run):
    chosen, touch, film, feed = (), False, False, None

    async def news(self, data):
        """What the plugin asks of its feed, answered as Plugins.fetch_reply does."""
        import json
        sizes = self.feed.sizes
        body = json.loads(data.get('body') or '{}')
        result = sizes.bounded(self.feed.answer(body['ask'].split(':', 1)[1], {k: str(v) for k, v in body['data'].items()}), mapped=True)
        print(f'  asked {body["ask"]} {body["data"]}: {sizes.json_size(result)} bytes', flush=True)
        await self.send({'v': 2, 'op': 'plugin', 'p': data.get('plugin') or 'nos_news', 'm': {'re': body['re'], 'ok': True, 'result': result}})

    async def later(self, asked, url):
        """A picture's answer, again when it met a layout on its way, as the app's own waits for it."""
        for _ in range(8):
            try:
                return await self.reply(asked, url)
            except RuntimeError:
                await asyncio.sleep(0.3)

    def answer(self, call):
        """The player's cover, asked for by the console's key and answered as the add-on answers it."""
        if call.service == 'esphome.screen_plugin' and self.feed:
            asyncio.get_running_loop().create_task(self.news(dict(call.data)))
        if call.service != 'esphome.screen_camera':
            return
        asked = run.asked(dict(call.data), self.screen)
        if self.feed and asked and str(asked.question.owner.kind).startswith('plugin_'):
            body, _ = run.painted(asked.question, [self.feed.photo(getattr(source, 'text', '') or '') for source in asked.question.sources])
            self.served = getattr(self, 'served', 0) + 1
            asyncio.get_running_loop().create_task(self.later(asked, self.pictures.url(f'{self.item.key}-news-{self.served}.bmp', body)))
            return
        if asked is None or any(source.kind != 'cover' for source in asked.question.sources):
            self.warnings.append(f'a question this script does not answer: {dict(call.data)}')
            return
        body, _ = run.painted(asked.question, [cover() for _ in asked.question.sources])
        self.served = getattr(self, 'served', 0) + 1
        asyncio.get_running_loop().create_task(self.reply(asked, self.pictures.url(f'{self.item.key}-cover-{self.served}.bmp', body)))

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
        self.dark_key = dark.key
        self.subscribe_logs()
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        await self.call('render_time', epoch=int(NOW.timestamp()))
        self.sender = send_layout.api_sender(self.client, services)
        self.screen = run.screen_of(self.item)
        self.client.subscribe_service_calls(self.answer)
        states = {entity: {'state': state, 'attributes': attributes} for entity, (_, state, attributes, _) in HOUSE.items()}
        region = dict(keepalive=120, clock_24h=True, numbers=NUMBERS, group_min=1, percent_space=False)
        from core import extras
        import calendar_feed
        import todo_feed
        shots = 0
        for name, spec in (({'waveshare7': PLUGGED7, 'jc8012p4a1-portrait': PLUGGED_TALL}.get(self.item.key, PLUGGED)) if self.feed else PAGES[self.item.key]).items():
            if self.chosen and name not in self.chosen:
                continue
            record = record_of(spec, TITLES.get(name))
            grid = send_layout.Grid(*spec[0])
            tiles = send_layout.compile_tiles(record['layout'], grid)
            values = []
            for i, tile in enumerate(tiles):
                entity = tile['entity']
                sky = entity.startswith('weather.')
                extra = extras(tile, states, send_layout.demo_forecast(NOW) if sky else None, None,
                               send_layout.demo_hourly(NOW) if sky else None, now=NOW, week=True) or {}
                if entity in ASKS:
                    extra = {**extra, **asks(entity)}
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
                if entity.startswith('plugin:'):
                    message['x'] = self.feed.sizes.fitted_data(self.feed.answer('news'), 2600)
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
        if self.feed:
            shots += await self.article()
        elif self.touch:
            shots += await self.fingers(region, states)
        return 1, shots

    async def article(self):
        """A tap on the leading headline opens its article; a finger scrolls it to the end."""
        wide, high = (await self.snapshot(self.out / '_frame.ppm')).size
        shots = 0
        # The pager at the feed's foot: forward twice, and back.
        foot, left, right = round(high * 0.95), round(wide * 0.08), round(wide * 0.29)
        for name, x in (('2', right), ('3', right), ('terug', left)):
            await self.finger([(x, foot)] * 2, rest=0.05)
            await asyncio.sleep(2)
            await self.render(f'blader-{name}')
            shots += 1
        await self.finger([(left, foot)] * 2, rest=0.05)
        await asyncio.sleep(1)
        for look, y in (('light', 0.55), ('dark', 0.68)):
            self.client.switch_command(self.dark_key, look == 'dark')
            await asyncio.sleep(1)
            await self.finger([(wide // 6, round(high * y))] * 2, rest=0.05)
            await asyncio.sleep(2.5)
            await self.render(f'artikel-{look}')
            for step in range(4):
                x = wide * 3 // 5
                await self.finger([(x, round(high * (0.8 - 0.05 * k))) for k in range(13)], step=0.02)
                await asyncio.sleep(1.2)
            await self.render(f'artikel-{look}-verder')
            shots += 2
            await self.finger([(4, 4), (4, 4)], rest=0.05)
            await asyncio.sleep(1)
        return shots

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

        async def ring(entity, colour, name):
            """(x, y, radius) of an entity's ring, found on the glass by the colour of its line."""
            from PIL import Image
            x, y = await middle(entity)
            await self.render(name)
            glass = Image.open(self.out / f'{name}.png').convert('RGB')
            on = [(px, py) for py in range(max(0, y - glass.height // 4), y + glass.height // 4) for px in range(x - glass.width // 6, x + glass.width // 6)
                  if 0 <= py < glass.height and colour(*glass.getpixel((px, py)))]
            radius = x - min(px for px, _ in on)
            return x, min(py for _, py in on) + radius, radius

        async def middle(entity):
            index = next(i for i, t in enumerate(tiles) if t['entity'] == entity)
            start = len(self.lines)
            await self.call('render_tile_center', index=index)
            line = await self.until(lambda text: f'tile_center index={index} ' in text, 10, 'render_tile_center', start)
            return tuple(int(part.split('=')[1]) for part in line.split()[-2:])

        def said(since):
            return [f'{c.service} {dict(c.data)}' for c in calls[since:] if not c.is_event]

        # The key at the foot of a thermostat's ring opens its modes; a tap on one sets it.
        warm = 'climate.airco' if self.item.board == 'guition' else 'climate.woonkamer'
        x, y, radius = await ring(warm, lambda r, g, b: r > 220 and 60 < g < 190 and b < 90, 'touch-warm')
        foot = (x, y + round(radius * 0.86))
        since = len(calls)
        await self.finger([foot, foot], rest=0.05)
        await asyncio.sleep(1)
        await self.render('touch-modes')
        print('  modes opened:', said(since) or 'no action, see touch-modes.png', flush=True)
        await self.finger([(4, y), (4, y)], rest=0.05)  # beside the card: it closes
        await asyncio.sleep(1)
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
        return 5


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='+')
    parser.add_argument('--only', default='')
    parser.add_argument('--touch', action='store_true')
    parser.add_argument('--film', action='store_true')
    parser.add_argument('--plugin', help='a folder of the NOS news plugin, built in')
    parser.add_argument('--feed', help='a folder with feed.xml and img/, for --plugin')
    args = parser.parse_args()
    host.host_core = dutch(host.host_core)
    Places.chosen = tuple(filter(None, args.only.split(',')))
    Places.touch, Places.film = args.touch, args.film
    if args.plugin:
        Places.feed = Feed(args.plugin, args.feed)
    out = run.REPO / '.esphome' / 'render' / 'places'
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures, failed = run.Pictures(), False
    for key in args.variants:
        build = host.Build(host.variant(key), tree=run.REPO, work=run.REPO / '.esphome' / 'render' / f'places-{key}', esphome=esphome,
                           plugin=args.plugin)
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
