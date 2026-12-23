"""The pictures of the editor's welcome tour (web/src/model/welcome.ts, docs/PAGES.md "The welcome"), each a picture of
the 10.1-inch (jc8012p4a1, lying) drawn by the real firmware as a host program (tools/render/host.py), driven by the
messages ESP Screens sends it, with no board and no Home Assistant. Every entity is made up and has every feature Home
Assistant gives its kind, so each card shows all it can; covers and camera pictures are photographs (covers.json, free
under the Unsplash License), never a real record's artwork. Only the cinema plugin shows real films, with TMDB's posters,
as it does on a screen.

This script draws the pages no stage of the harness draws whole: a home's energy dashboard, a player's cover grown large
among the room's tiles, a page of meters, the climate card a tap opens, controls on the tiles, an alert and a doorbell's
ring. The rest comes from the harness and the plugin bench. The recipe, with ESPHome's Python (`uv run --no-project
--python 3.13 --with esphome==2026.11.1 --with pillow python ...`), ESPHOME set, and every output under one ROOT:

    tools/render/welcome.py --out ROOT/welcome
    COVER_PHOTOS=.esphome/covers KEPT_PAGES_HOST=1 tools/render/run.py jc8012p4a1 --only media --out ROOT/media
    tools/render/welcome.py --floorplan ROOT/flat.png
    VACUUM_MAP=ROOT/flat.png tools/render/run.py jc8012p4a1 --only vacuum --out ROOT/vacuum
    tools/render/run.py jc8012p4a1 --only calendar|weather|saver --out ROOT/<the stage>
    KEPT_PAGES_HOST=1 PICTURES_HOST_BYTES=6291456 tools/render/map_tiles.py jc8012p4a1 --tiles <vector tiles> --out ROOT/map
    TESSERA_TREE=<this tree> tools/bench.py <plugin> --board jc8012p4a1 --out ROOT/plugins/<plugin>   (tessera-plugins)
        for new_music, the community's tessera-alarm-clock, and three copies with a preview.yaml of this folder:
        tessera-radio with welcome_radio_preview.yaml (radio-showcase: a player that plays), plane_radar with
        welcome_radar_preview.yaml (radar-showcase: the radar alone on its tile), and cinema with
        welcome_cinema_preview.yaml and its posters fetched into preview/ (cinema-showcase: the films of the day)
    tools/render/welcome.py --export ROOT        writes web/src/assets/welcome/*.webp (SHOTS)

welcome.py itself fetches the photos into .esphome/covers, and builds with KEPT_PAGES_HOST=1 and the picture store of a
P4 board (PICTURES_HOST_BYTES), so a cover as large as the page is drawn whole, and with the audio of a board that plays
and hears (HW_SPEAKER, HW_MICROPHONE), so a doorbell's ring has its key to talk. Shots of a run land in
<out>/<variant>/<page>-<look>.png.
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
import core  # noqa: E402
import media_art  # noqa: E402
import media_library  # noqa: E402
import meter_pages  # noqa: E402
import features  # noqa: E402

FIXTURES = run.REPO / 'tests/fixtures/energy'
MOMENT = run.MOMENT
PLAYING = 8321599


def curve(low, high, peak, now, hours=24, unrest=0.0):
    """Hourly samples of the last day ending in `now`: low far from the peak hour, high at it."""
    values = []
    for h in range(hours):
        hour = (MOMENT.hour - hours + 1 + h) % 24
        distance = min(abs(hour - peak), 24 - abs(hour - peak))
        level = 0.5 + 0.5 * math.cos(math.pi * min(distance, 10) / 10) + unrest * math.sin(h * 1.7)
        values.append(round(low + (high - low) * max(0.0, min(1.0, level)), 2))
    gap = now - values[-1]
    for i in range(hours - 6, hours):
        values[i] = round(values[i] + gap * (i - hours + 7) / 6, 2)
    return values


def sensor(value, unit, device_class=None, **more):
    attributes = {'unit_of_measurement': unit, 'state_class': 'measurement', **more}
    if device_class:
        attributes['device_class'] = device_class
    return {'state': str(value), 'attributes': attributes}


def energy_page():
    """A home on a sunny noon: the energy card over three by three cells, the weather's days, today's solar and what
    went back, the car's charger and the battery as meters, and the day's curves."""
    data = json.loads((FIXTURES / 'full-noon.json').read_text())
    states = dict(data['states'])
    # The devices by the names a home gives them (the fixture has Home Assistant's own, from the sensors).
    for entity, name in (('sensor.heat_pump_power', 'Heat pump'), ('sensor.washing_machine_power', 'Washing machine'),
                         ('sensor.wallbox_charging_power', 'Car'), ('sensor.fridge_power', 'Fridge'), ('sensor.office_power', 'Office')):
        if entity in states:
            states[entity] = {**states[entity], 'attributes': {**states[entity].get('attributes', {}), 'friendly_name': name}}
    states.update({
        'weather.home': {'state': 'sunny', 'attributes': {'temperature': 21.0, 'temperature_unit': '°C', 'humidity': 48, 'wind_speed': 9.0,
                                                          'wind_speed_unit': 'km/h', 'apparent_temperature': 21.4, 'pressure': 1018, 'pressure_unit': 'hPa',
                                                          'precipitation_unit': 'mm', 'supported_features': 3}},
        'sensor.solar_today': sensor(18.4, 'kWh', 'energy', state_class='total_increasing'),
        'sensor.returned_today': sensor(6.2, 'kWh', 'energy', state_class='total_increasing'),
        'sensor.ev_charger': sensor(3.7, 'kW', 'power'),
        'sensor.home_battery': sensor(64, '%', 'battery'),
        'sensor.solar_power': sensor(5200, 'W', 'power'),
        'climate.heat_pump': {'state': 'heat', 'attributes': {'current_temperature': 21.0, 'temperature': 21, 'hvac_action': 'idle', 'hvac_modes': ['off', 'heat', 'cool', 'auto'],
                                                              'min_temp': 7, 'max_temp': 35, 'target_temp_step': 0.5, 'supported_features': 385}},
        'select.washing_machine': {'state': 'Cotton eco', 'attributes': {'options': ['Cotton', 'Cotton eco', 'Synthetics', 'Wool', 'Quick 30']}},
        'sensor.living_room': sensor(21.5, '°C', 'temperature'),
        'sensor.car_battery': sensor(78, '%', 'battery'),
        'light.kitchen': {'state': 'on', 'attributes': {'brightness': 171, 'color_mode': 'brightness', 'supported_color_modes': ['brightness']}},
        'light.garden': {'state': 'off', 'attributes': {'supported_color_modes': ['onoff']}},
    })
    tiles = [
        dict(entity='screen.energy', name='', slot=0, options={'size': '3x3'}),
        dict(entity='weather.home', name='', slot=3, options={'size': 'wide', 'display': 'forecast'}),
        # The day's numbers as meters (docs/METER.md): a ring, a bar of cells, a tape, and the battery's bands.
        dict(entity='sensor.solar_today', name='Solar today', slot=8,
             options={'display': 'meter', 'icon': 'solar-power', 'colors': ['amber'], 'min': 0, 'max': 25}),
        dict(entity='sensor.returned_today', name='Returned today', slot=9,
             options={'display': 'meter', 'meter': 'bar', 'icon': 'flash', 'colors': ['teal'], 'min': 0, 'max': 10}),
        dict(entity='sensor.ev_charger', name='EV charger', slot=13,
             options={'display': 'meter', 'meter': 'tape', 'icon': 'ev-station', 'colors': ['green'], 'min': 0, 'max': 11}),
        dict(entity='sensor.home_battery', name='Battery', slot=14,
             options={'display': 'meter', 'icon': 'home-battery', **meter_pages.BATTERY, 'min': 0, 'max': 100}),
        dict(entity='sensor.solar_power', name='Solar power', slot=15, options={'size': 'wide', 'display': 'graph', 'icon': 'solar-power'}),
        dict(entity='climate.heat_pump', name='Heat pump', slot=17, options={'icon': 'heat-pump'}),
        dict(entity='select.washing_machine', name='Washing machine', slot=18, options={'size': 'wide', 'icon': 'washing-machine'}),
        dict(entity='sensor.living_room', name='Living room', slot=20, options={'size': 'wide', 'display': 'graph', 'icon': 'sofa'}),
        dict(entity='sensor.car_battery', name='Car battery', slot=22, options={'icon': 'car-electric'}),
        dict(entity='light.kitchen', name='Kitchen', slot=23, options={}),
        dict(entity='light.garden', name='Garden', slot=24, options={}),
    ]
    history = {'sensor.solar_power': curve(0, 5600, 13, 5200), 'sensor.living_room': curve(19.4, 22.6, 16, 21.5, unrest=0.03),
               'sensor.solar_today': curve(0, 18.4, 23, 18.4), 'sensor.returned_today': curve(0, 6.2, 23, 6.2),
               'sensor.ev_charger': curve(0, 7.4, 2, 3.7), 'sensor.home_battery': curve(35, 92, 15, 64)}
    return 'energy', 'Energy', tiles, states, history, data['prefs']


def music_page():
    """A living room with its player's cover grown large, the lights and scenes beside it and the other rooms' players."""
    def player(name, title, artist, album, volume, state='playing', picture=True):
        attributes = {'friendly_name': name, 'volume_level': volume, 'is_volume_muted': False, 'media_title': title, 'media_artist': artist,
                      'media_album_name': album, 'media_duration': 274, 'media_position': 81, 'media_position_updated_at': MOMENT.isoformat(),
                      'shuffle': True, 'repeat': 'all', 'supported_features': PLAYING}
        if picture:
            attributes['entity_picture'] = f'/api/media_player_proxy/media_player.{name.lower().replace(" ", "_")}?token=x&cache=ram'
        return {'state': state, 'attributes': attributes, 'last_changed': MOMENT.isoformat()}
    states = {
        'media_player.living_room': player('Living room', 'Evening Drive', 'Nova Coast', 'Low Sun', 0.42),
        'media_player.kitchen': player('Kitchen', 'Tidal Rooms', 'Harbour Lights', 'Tidal Rooms', 0.25),
        'media_player.bedroom': player('Bedroom', 'Slow Rain', 'Aurora Fields', 'Night Glass', 0.12, state='paused', picture=False),
        'light.living_room': {'state': 'on', 'attributes': {'brightness': 150, 'color_mode': 'color_temp', 'color_temp_kelvin': 2700,
                                                             'min_color_temp_kelvin': 2000, 'max_color_temp_kelvin': 6500,
                                                             'supported_color_modes': ['color_temp', 'hs']}},
        'light.reading_lamp': {'state': 'on', 'attributes': {'brightness': 90, 'color_mode': 'brightness', 'supported_color_modes': ['brightness']}},
        'scene.movie_night': {'state': (MOMENT.replace(hour=8)).isoformat(), 'attributes': {'icon': 'mdi:movie-open'}},
        'scene.dinner': {'state': (MOMENT.replace(hour=7)).isoformat(), 'attributes': {'icon': 'mdi:silverware-fork-knife'}},
        'cover.curtains': {'state': 'open', 'attributes': {'current_position': 70, 'device_class': 'curtain', 'supported_features': 15}},
        'climate.living_room': {'state': 'heat', 'attributes': {'current_temperature': 21.5, 'temperature': 21, 'hvac_action': 'heating',
                                                                'hvac_modes': ['off', 'heat', 'auto'], 'min_temp': 7, 'max_temp': 30,
                                                                'target_temp_step': 0.5, 'supported_features': 385}},
    }
    tiles = [
        dict(entity='media_player.living_room', name='Living room', slot=0, options={'size': '3x3', 'display': 'cover', 'controls': 'volume_playback', 'icon': 'speaker'}),
        dict(entity='scene.movie_night', name='Movie night', slot=3, options={}),
        dict(entity='scene.dinner', name='Dinner', slot=4, options={}),
        dict(entity='light.living_room', name='Ceiling', slot=8, options={'size': 'wide'}),
        dict(entity='light.reading_lamp', name='Reading lamp', slot=13, options={'size': 'wide'}),
        dict(entity='cover.curtains', name='Curtains', slot=15, options={'size': 'wide'}),
        dict(entity='climate.living_room', name='Living room', slot=17, options={}),
        dict(entity='media_player.kitchen', name='Kitchen', slot=18, options={'size': 'wide', 'display': 'cover', 'controls': 'playback', 'icon': 'speaker'}),
        dict(entity='media_player.bedroom', name='Bedroom', slot=20, options={'size': 'wide', 'controls': 'playback', 'icon': 'speaker'}),
        dict(entity='light.floor_lamp', name='Floor lamp', slot=22, options={'icon': 'floor-lamp'}),
        dict(entity='sensor.living_room_temperature', name='Temperature', slot=23, options={'size': 'wide', 'display': 'graph', 'icon': 'thermometer'}),
    ]
    states['light.floor_lamp'] = {'state': 'off', 'attributes': {'supported_color_modes': ['brightness']}}
    states['sensor.living_room_temperature'] = sensor(21.5, '°C', 'temperature')
    history = {'sensor.living_room_temperature': curve(19.2, 22.4, 17, 21.5, unrest=0.03)}
    return 'music', 'Living room', tiles, states, history, None


def climate_page():
    """A room's air with every feature Home Assistant gives a climate entity: a range to keep between, its modes, fan
    speeds, swing up and down and side to side, and presets; a heating thermostat and the room's air beside it. The
    air conditioner is tapped open for its card."""
    states = {
        'climate.living_room_ac': {'state': 'heat_cool', 'attributes': {
            'current_temperature': 20.5, 'target_temp_low': 19.5, 'target_temp_high': 24, 'target_temp_step': 0.5, 'min_temp': 16, 'max_temp': 30,
            'current_humidity': 46, 'hvac_action': 'heating', 'hvac_modes': ['off', 'heat_cool', 'heat', 'cool', 'dry', 'fan_only'],
            'fan_modes': ['auto', 'low', 'medium', 'high'], 'fan_mode': 'auto', 'swing_modes': ['off', 'vertical', 'horizontal', 'both'],
            'swing_mode': 'vertical', 'swing_horizontal_modes': ['off', 'left', 'center', 'right', 'wide'], 'swing_horizontal_mode': 'wide',
            'preset_modes': ['none', 'eco', 'comfort', 'sleep', 'boost'], 'preset_mode': 'comfort', 'supported_features': 955}},
        'climate.bedroom': {'state': 'heat', 'attributes': {'current_temperature': 18.5, 'temperature': 19, 'hvac_action': 'heating',
                                                            'hvac_modes': ['off', 'heat', 'auto'], 'preset_modes': ['eco', 'comfort', 'away'], 'preset_mode': 'eco',
                                                            'min_temp': 7, 'max_temp': 30, 'target_temp_step': 0.5, 'supported_features': 401}},
        'climate.bathroom': {'state': 'heat', 'attributes': {'current_temperature': 22.5, 'temperature': 23, 'hvac_action': 'idle',
                                                             'hvac_modes': ['off', 'heat'], 'min_temp': 7, 'max_temp': 30, 'target_temp_step': 0.5, 'supported_features': 385}},
        'sensor.living_room_humidity': sensor(46, '%', 'humidity'),
        'sensor.living_room_co2': sensor(620, 'ppm', 'carbon_dioxide'),
        'fan.ceiling_fan': {'state': 'on', 'attributes': {'percentage': 40, 'percentage_step': 20, 'oscillating': False, 'direction': 'forward',
                                                          'preset_modes': ['auto', 'sleep'], 'supported_features': 63}},
    }
    tiles = [
        dict(entity='climate.living_room_ac', name='Living room', slot=0, options={'size': 'square', 'icon': 'air-conditioner'}),
        dict(entity='climate.bedroom', name='Bedroom', slot=2, options={'size': 'wide', 'icon': 'radiator'}),
        dict(entity='climate.bathroom', name='Bathroom', slot=4, options={'icon': 'radiator'}),
        dict(entity='sensor.living_room_humidity', name='Humidity', slot=7, options={'display': 'meter', 'icon': 'water-percent', 'min': 0, 'max': 100}),
        dict(entity='sensor.living_room_co2', name='Air quality', slot=8, options={'size': 'wide', 'display': 'graph', 'icon': 'molecule-co2'}),
        dict(entity='fan.ceiling_fan', name='Ceiling fan', slot=10, options={'size': 'wide'}),
    ]
    history = {'sensor.living_room_humidity': curve(41, 58, 8, 46), 'sensor.living_room_co2': curve(430, 980, 21, 620, unrest=0.05)}
    return 'climate', 'Climate', tiles, states, history, None


def controls_page():
    """Controls on the tiles themselves (catalogue/<type>.yaml `controls`): a colour lamp's brightness with its presets,
    blinds with their position and their slats, a thermostat's setpoint and mode, a lamp that dims, presets in a row,
    curtains, a fan, a player's volume and a humidifier, each at a size that shows its keys."""
    colour = {'supported_color_modes': ['color_temp', 'hs'], 'min_color_temp_kelvin': 2000, 'max_color_temp_kelvin': 6500}
    states = {
        'light.living_room': {'state': 'on', 'attributes': {'brightness': 204, 'color_mode': 'color_temp', 'color_temp_kelvin': 2700, **colour}},
        'cover.blinds': {'state': 'open', 'attributes': {'current_position': 60, 'current_tilt_position': 50, 'device_class': 'blind', 'supported_features': 255}},
        'climate.bedroom': {'state': 'heat', 'attributes': {'current_temperature': 18.5, 'temperature': 19.5, 'hvac_action': 'heating',
                                                            'hvac_modes': ['off', 'heat', 'auto'], 'min_temp': 7, 'max_temp': 30, 'target_temp_step': 0.5,
                                                            'supported_features': 385}},
        'light.kitchen': {'state': 'on', 'attributes': {'brightness': 171, 'color_mode': 'brightness', 'supported_color_modes': ['brightness']}},
        'light.dining': {'state': 'on', 'attributes': {'brightness': 115, 'color_mode': 'hs', 'hs_color': [280, 41], **colour}},
        'fan.ceiling': {'state': 'on', 'attributes': {'percentage': 60, 'percentage_step': 20, 'supported_features': 49}},
        'climate.living_room': {'state': 'heat', 'attributes': {'current_temperature': 21.0, 'temperature': 21.5, 'hvac_action': 'heating',
                                                                'hvac_modes': ['off', 'heat', 'cool', 'auto'], 'min_temp': 7, 'max_temp': 30,
                                                                'target_temp_step': 0.5, 'supported_features': 385}},
        'cover.curtains': {'state': 'opening', 'attributes': {'current_position': 40, 'device_class': 'curtain', 'supported_features': 15}},
        'lock.front_door': {'state': 'locked', 'attributes': {'supported_features': 0}},
        'media_player.kitchen_speaker': {'state': 'playing', 'attributes': {'volume_level': 0.35, 'is_volume_muted': False, 'media_title': 'Blue Hour',
                                                                            'media_artist': 'Juno Bay', 'supported_features': PLAYING}},
        'humidifier.bedroom': {'state': 'on', 'attributes': {'humidity': 50, 'current_humidity': 44, 'min_humidity': 30, 'max_humidity': 80,
                                                             'action': 'humidifying', 'device_class': 'humidifier', 'supported_features': 0}},
        'switch.coffee': {'state': 'on', 'attributes': {'icon': 'mdi:coffee-maker'}},
    }
    presets = [{'b': 100, 'k': 4000}, {'b': 70, 'k': 2700}, {'b': 30, 'k': 2200}, {'b': 60, 'h': 280, 's': 41}]
    tiles = [
        dict(entity='light.living_room', name='Living room', slot=0, options={'size': 'square', 'controls': 'brightness_presets', 'presets': presets}),
        dict(entity='cover.blinds', name='Blinds', slot=2, options={'size': 'square', 'controls': 'position_tilt'}),
        dict(entity='climate.bedroom', name='Bedroom', slot=4, options={'size': 'tall', 'controls': 'setpoint_mode', 'icon': 'radiator'}),
        dict(entity='light.kitchen', name='Kitchen', slot=10, options={'size': 'wide', 'controls': 'brightness'}),
        dict(entity='light.dining', name='Dining table', slot=12, options={'size': 'wide', 'controls': 'presets', 'presets': presets[1:] + [{'b': 80, 'h': 30, 's': 70}]}),
        dict(entity='fan.ceiling', name='Ceiling fan', slot=14, options={}),
        dict(entity='climate.living_room', name='Living room', slot=15, options={'size': 'wide', 'controls': 'setpoint', 'icon': 'thermostat'}),
        dict(entity='cover.curtains', name='Curtains', slot=17, options={'size': 'wide', 'controls': 'buttons'}),
        dict(entity='lock.front_door', name='Front door', slot=19, options={}),
        dict(entity='media_player.kitchen_speaker', name='Kitchen', slot=20, options={'size': 'wide', 'controls': 'volume', 'icon': 'speaker'}),
        dict(entity='humidifier.bedroom', name='Humidifier', slot=22, options={'size': 'wide', 'controls': 'slider'}),
        dict(entity='switch.coffee', name='Coffee', slot=24, options={}),
    ]
    return 'controls', 'Living room', tiles, states, {}, None


def meters_page():
    """Every way a sensor shows a number, side by side (docs/METER.md): rings, tapes and bars of cells at one cell, two
    and four, with the colours of their bands (CO2, a battery, a load, noise), a sensor's day as a graph and one large
    value; the sensors of meter_pages.py, each with a day of history."""
    m = meter_pages
    graph = lambda key: (key, {'display': 'graph', 'icon': m.ICONS[key]})
    large = lambda key: (key, {'display': 'watch', 'icon': m.ICONS[key]})
    cells = m.place([
        (m.meter('living'), (0, 0, 2, 2)), (m.meter('office_co2', 'bar', **m.CO2), (2, 0, 1, 2)),
        (m.meter('outside', 'tape'), (3, 0, 2, 1)),
        (m.meter('phone', **m.BATTERY), (3, 1, 1, 1)), (m.meter('bathroom', 'tape'), (4, 1, 1, 1)),
        (m.meter('house', 'tape'), (0, 2, 2, 1)), (m.meter('cpu', 'bar', **m.GREEN_ORANGE_RED), (2, 2, 1, 1)),
        (large('pressure'), (3, 2, 1, 1)), (m.meter('noise', **m.GREEN_ORANGE_RED), (4, 2, 1, 1)),
        (graph('solar'), (0, 3, 2, 1)), (m.meter('wind', 'bar'), (2, 3, 1, 2)), (m.meter('memory', 'bar'), (3, 3, 2, 1)),
        (m.meter('grid', 'bar'), (0, 4, 2, 1)), (m.meter('fridge', 'tape'), (3, 4, 1, 1)), (m.meter('freezer'), (4, 4, 1, 1)),
    ])
    tiles, states, history = [], {}, {}
    for n, (key, options, c, r, w, h) in enumerate(cells):
        entity = f'sensor.{key}_{n}'
        size = m.NAMES.get((w, h), f'{w}x{h}')
        tiles.append(dict(entity=entity, name=m.SENSORS[key][0], slot=r * 5 + c, options={**options, 'size': size}))
        states[entity] = m.state_of(key)
        history[entity] = m.day(key)
    return 'meters', 'Sensors', tiles, states, history, None


SCENES = [energy_page, music_page, meters_page, climate_page, controls_page]
# The tile tapped open on a scene's page for the card it shows (a shot <page>-card-<look>).
OPENED = {'climate': 'climate.living_room_ac'}
# The cover each player shows (media_art's seeds).
COVERS = {'media_player.living_room': 0, 'media_player.kitchen': 1}


class Welcome(run.Run):
    def __init__(self, build, out, pictures):
        super().__init__(build, out, pictures, (1280, 720))
        self.served, self.compiled = 0, []

    def answer(self, call):
        """A player's cover, as the add-on paints it (picture_service, picture_sources): a drawn cover for every one asked."""
        if call.service != 'esphome.screen_camera':
            return
        asked = run.asked(dict(call.data), self.screen)
        if asked is not None and asked.what == 'camera.front_door':
            # A doorbell's ring (module doorbell): the camera at the door, a photo of a visitor (covers.json, door.jpg).
            async def ring():
                photo = (Path(os.environ['COVER_PHOTOS']) / 'door.jpg').read_bytes()
                body, _ = run.painted(asked.question, [photo], [{}])
                await self.reply(asked, self.pictures.url('welcome-door.bmp', body))
            task = asyncio.get_running_loop().create_task(ring())
            task.add_done_callback(lambda t: t.exception() and self.warnings.append(f'door failed: {t.exception()!r}'))
            return
        # A player's own card asks for its cover, a tile set to its cover for the picture of the tile (by its index).
        if asked is None or not {source.kind for source in asked.question.sources} <= {'cover', 'tile'}:
            return
        # Each player its own record: the living room plays Low Sun (media_art's first), the kitchen Tidal Rooms.
        def seed(source):
            tile = self.compiled[int(source.ref)] if str(source.ref).isdigit() and int(source.ref) < len(self.compiled) else {}
            return COVERS.get(tile.get('entity') or source.param('entity') or source.ref, 0)
        async def reply():
            body, _ = run.painted(asked.question, [media_art.png(seed(source), 640) for source in asked.question.sources])
            self.served += 1
            await self.reply(asked, self.pictures.url(f'welcome-cover-{self.served}.bmp', body))
        task = asyncio.get_running_loop().create_task(reply())
        task.add_done_callback(lambda t: t.exception() and self.warnings.append(f'cover failed: {t.exception()!r}'))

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
        await self.call('render_time', epoch=int(MOMENT.timestamp()))
        shape = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]
        side = shape['orientations']['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        if (grid.columns, grid.rows) != (5, 5):
            raise RuntimeError(f'the welcome pages are laid out for a grid of 5 x 5, not {grid.columns} x {grid.rows}')
        self.sender = send_layout.api_sender(self.client, services)
        region = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)
        scenes = [scene() for scene in SCENES]
        tiles, states, history, energy = [], {}, {}, None
        for page, (_, _, page_tiles, page_states, page_history, prefs) in enumerate(scenes):
            for tile in page_tiles:
                tiles.append({**tile, 'slot': page * grid.slots + tile['slot']})
            states.update(page_states)
            history.update(page_history)
            energy = prefs or energy
        layout = dict(title='Home', tiles=tiles, page_titles=[title for _, title, *_ in scenes])
        record = send_layout.migrate_legacy(layout, grid)
        compiled = send_layout.compile_tiles(record['layout'], grid)
        self.compiled = compiled
        forecast, hourly = send_layout.demo_forecast(MOMENT), send_layout.demo_hourly(MOMENT)
        values = []
        for i, tile in enumerate(compiled):
            entity = tile['entity']
            weather = entity.startswith('weather.')
            extra = core.extras(tile, states, forecast if weather else None, None, hourly if weather else None, now=MOMENT, week=True,
                                **({'energy': energy} if entity == 'screen.energy' else {})) or {}
            if entity.startswith('media_player.'):
                # The card's ground, as the add-on reads it from the cover that plays (media_library.ground_colours).
                pictured = 'entity_picture' in states[entity]['attributes']
                ground = media_library.ground_colours(media_art.png(COVERS.get(entity, 0))) if pictured else None
                extra = {**extra, **media_library.player_extras(states[entity]['attributes'], PLAYING, ground, True)}
            message = send_layout.state_message(i, tile, states, extra, week=True)
            if entity in history:
                message['history'] = {'hours': 24, 'values': history[entity]}
            values.append(message)
        bars = [[{'k': 'clock'}] for _ in record['layout']['pages']]
        await self.sender.synchronize(self.inbox.object_id, record, region, values, bars)
        shots = 0
        for look in ('light', 'dark'):
            self.client.switch_command(dark.key, look == 'dark')
            await asyncio.sleep(1.2)
            for page, (name, *_) in enumerate(scenes):
                await self.call('render_page', page=page)
                await self.page_done(page)
                await asyncio.sleep(1.5)
                await self.render(f'{name}-{look}', timeout=8)
                shots += 1
                if name in OPENED:
                    # A tap on the tile's head (its name), where no control of the tile is: the card opens.
                    x1, y1, _, _ = (await self.cards())[OPENED[name]]['box']
                    await self.tap(x1 + 120, y1 + 36)
                    await asyncio.sleep(1.5)
                    await self.render(f'{name}-card-{look}', timeout=8)
                    shots += 1
                    # The card's back key, at the top bar's left.
                    await self.tap(48, 44)
                    await asyncio.sleep(0.8)
            if look == 'light':
                # An alert an automation shows (docs/ARCHITECTURE.md, "An alert's life"), with two keys, over page 1.
                await self.call('render_page', page=0)
                await self.page_done(0)
                await self.call('show_alert_choice', title='Garage door open', subtitle='For 10 minutes now',
                                icon='garage', color='', button_text='Close it', button_color='red', button2_text='Leave it',
                                button2_color='', timeout=0, flash=False)
                await asyncio.sleep(1.5)
                await self.render('alert-light', timeout=8)
                shots += 1
                await self.call('dismiss_alert')
                await asyncio.sleep(0.8)
                # A doorbell rings (docs/DOORBELL.md): its camera opens over the page with a key to talk and the door's
                # lock, as on a P4 that plays and hears (the build's HW_SPEAKER and HW_MICROPHONE, features.py's talk).
                await self.call('render_talk', present=True, state=0, bar=0.0)
                start = len(self.lines)
                await self.send({'v': 1, 'op': 'doorbell', 'e': 'camera.front_door', 'n': 'Front door', 'k': 'welcome1',
                                 'r': int(MOMENT.timestamp()) - 20, 'd': 1, 'ds': 'locked', 'tk': features.TALK_LINK})
                await self.until(lambda line: 'for a ring' in line, 10, 'doorbell: the view never opened', start)
                await asyncio.sleep(2.5)
                await self.render('doorbell-light', timeout=8)
                shots += 1
                await self.send({'v': 1, 'op': 'doorbell', 'k': 'welcome1', 'c': 1})
                await asyncio.sleep(1.0)
                await self.call('render_talk', present=False, state=0, bar=0.0)
        self.client.switch_command(dark.key, False)
        return len(scenes), shots


def floorplan():
    """A robot's map as an integration draws it, of a made-up flat (run.py's VACUUM_MAP): 4-pixel cells, loud room
    colours, walls, furniture and specks, the robot on its way. Nobody's home."""
    import io
    from PIL import Image, ImageDraw
    g, w, h = 4, 190, 118
    cells = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(cells)
    wall = (93, 109, 126, 255)
    # The flat's outline, then the rooms inside it (x0, y0, x1, y1), each a loud colour as Roborock draws them.
    d.rectangle((2, 2, 187, 115), fill=wall)
    living = (133, 193, 233, 255); kitchen = (240, 178, 122, 255); hall = (165, 105, 189, 255)
    bed = (217, 136, 128, 255); bath = (118, 215, 196, 255); study = (247, 220, 111, 255); nursery = (174, 214, 241, 255)
    rooms = [
        ((4, 4, 92, 70), living), ((4, 72, 56, 113), kitchen), ((58, 72, 92, 113), living),   # an L-shaped living room
        ((94, 4, 110, 113), hall),
        ((112, 4, 185, 46), bed), ((112, 48, 146, 76), bath), ((148, 48, 185, 76), study), ((112, 78, 185, 113), nursery),
    ]
    for box, colour in rooms:
        d.rectangle(box, fill=colour)
    # Doors: gaps in the walls between rooms.
    for box, colour in [((92, 30, 94, 40), living), ((110, 20, 112, 28), hall), ((110, 58, 112, 66), hall),
                        ((146, 60, 148, 66), study), ((110, 92, 112, 100), hall), ((20, 70, 34, 72), kitchen),
                        ((56, 80, 58, 98), living)]:
        d.rectangle(box, fill=colour)
    # Furniture the robot drives around: a sofa, a table, a bed, cupboards (wall islands it cannot enter).
    for box in [(10, 8, 40, 14), (60, 40, 74, 52), (140, 10, 170, 26), (6, 100, 30, 111), (150, 84, 170, 90)]:
        d.rectangle(box, fill=wall)
    # The living room is one L: no wall between its two parts.
    d.rectangle((58, 70, 92, 72), fill=living)
    # Specks: chair legs.
    for x, y in ((24, 56), (30, 60), (80, 92), (128, 34), (160, 100), (50, 64)):
        cells.putpixel((x, y), wall)
    image = cells.resize((w * g, h * g), Image.NEAREST)
    dd = ImageDraw.Draw(image)
    # The robot, on its way through the living room.
    dd.ellipse((200, 120, 236, 156), fill=(255, 255, 255, 255), outline=(0, 0, 0, 255), width=2)
    out = io.BytesIO()
    image.save(out, 'PNG')
    return out.getvalue()


# The welcome tour's pictures (web/src/model/welcome.ts), each a picture of the 10.1 lying down: its path under the
# renders' root (--export ROOT), as the module docstring's recipe lays them out. A list is a page put together from tiles
# the plugin bench drew in one look, each at its column and row of the 10.1's grid of 5 x 5, under page 1's top bar.
SHOTS = {
    'energy': 'welcome/jc8012p4a1/energy-light.png',
    'calendar': 'calendar/jc8012p4a1/calendar-full.png',
    'climate': 'welcome/jc8012p4a1/climate-card-light.png',
    'vacuum': 'vacuum/jc8012p4a1/vacuum-card-cleaning.png',
    'music': 'welcome/jc8012p4a1/music-light.png',
    'albums': 'media/jc8012p4a1/media-albums.png',
    'map': 'map/jc8012p4a1/full-light.png',
    'controls': 'welcome/jc8012p4a1/controls-light.png',
    'meters': 'welcome/jc8012p4a1/meters-light.png',
    'weather': 'weather/jc8012p4a1/weather-full.png',
    'clocks': 'saver/jc8012p4a1/saver-face-bauhaus.png',
    'events': 'welcome/jc8012p4a1/doorbell-light.png',
    'events-alert': 'welcome/jc8012p4a1/alert-light.png',
    'plugins': ('dark', [('plugins/radar-showcase/jc8012p4a1/tile-1-radar-3x2-dark.png', 0, 0),
                         ('plugins/tessera-alarm-clock/jc8012p4a1/tile-1-alarm-2x2-dark.png', 3, 0),
                         ('plugins/cinema-showcase/jc8012p4a1/tile-1-tonight-3x2-dark.png', 0, 2),
                         ('plugins/radio-showcase/jc8012p4a1/tile-1-radio-2x2-dark.png', 3, 2),
                         ('plugins/new_music/jc8012p4a1/tile-1-new-music-3x1-dark.png', 0, 4),
                         ('plugins/cinema-showcase/jc8012p4a1/tile-2-one-film-2x1-dark.png', 3, 4)]),
}
# Where the cells of the 10.1's grid start on its glass (read from its renders: a margin of 15, cells of 252.7 by 132 with
# gaps of 12), and the ground the bench leaves round a tile's card.
COLUMNS, ROWS, BENCH_MARGIN = (15, 268, 520, 773, 1026), (51, 195, 339, 483, 627), 3


def page_of(root, look, tiles):
    """A page of the 10.1 put together from tiles the plugin bench drew in one look (light or dark): the ground and the
    top bar of the bench's own page 1 in that look (Home and its clock), each tile pasted at its cell."""
    from PIL import Image
    ground = Image.open(root / f'plugins/new_music/jc8012p4a1/page-1-{look}.png').convert('RGB')
    page = Image.new('RGB', ground.size, ground.getpixel((640, 795)))
    page.paste(ground.crop((0, 0, ground.width, ROWS[0] - BENCH_MARGIN)), (0, 0))
    for path, column, row in tiles:
        with Image.open(root / path) as tile:
            page.paste(tile.convert('RGB'), (COLUMNS[column] - BENCH_MARGIN, ROWS[row] - BENCH_MARGIN))
    return page


def export(root, target):
    """Every picture of SHOTS as web/src/assets/welcome/<id>.webp, at the glass's own size."""
    from PIL import Image
    target.mkdir(parents=True, exist_ok=True)
    for name, source in SHOTS.items():
        image = page_of(root, *source) if isinstance(source, tuple) else Image.open(root / source).convert('RGB')
        image.save(target / f'{name}.webp', 'WEBP', quality=80, method=6)
        print(f'{name}: {(target / f"{name}.webp").stat().st_size // 1024} KB', flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='*', default=['jc8012p4a1'])
    parser.add_argument('--floorplan', type=Path, metavar='PNG', help='write the robot\'s map of a made-up flat for run.py\'s '
                        'VACUUM_MAP, and build nothing')
    parser.add_argument('--export', type=Path, metavar='ROOT', help='write the tour\'s pictures from the renders under ROOT '
                        'into web/src/assets/welcome, and build nothing')
    parser.add_argument('--out', type=Path, default=run.REPO / '.esphome' / 'welcome' / 'out')
    parser.add_argument('--work', type=Path, help='where the host builds go (default: .esphome/render/build)')
    args = parser.parse_args()
    if args.floorplan:
        args.floorplan.write_bytes(floorplan())
        return
    if args.export:
        export(args.export.resolve(), run.REPO / 'web' / 'src' / 'assets' / 'welcome')
        return
    args.out = args.out.resolve()
    # Covers are photographs (covers.json), and the program keeps its pictures as a board with PSRAM does, so a page of
    # several covers shows them all (picture_store_lvgl.h, KEPT_PAGES_HOST).
    os.environ.setdefault('COVER_PHOTOS', str(media_art.fetch_photos(run.REPO / '.esphome' / 'covers')))
    os.environ.setdefault('KEPT_PAGES_HOST', '1')
    # ...with the store of a P4 board (6 MB of its 32), so a picture as large as the 10-inch's page is drawn whole.
    os.environ.setdefault('PICTURES_HOST_BYTES', str(6 << 20))
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures = run.Pictures()
    for key in args.variants:
        item = host.variant(key)
        # With the audio of a board that plays and hears, so a doorbell's ring has its key to talk (features.py).
        build = host.Build(item, tree=run.REPO, work=args.work, esphome=esphome, defines=('HW_SPEAKER', 'HW_MICROPHONE'))
        started = time.monotonic()
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-6000:]}', flush=True)
            continue
        study = Welcome(build, args.out / key, pictures)
        try:
            summary = asyncio.run(study.run())
        except Exception as error:
            summary = f'stopped: {type(error).__name__}: {error}'
        print(f'{key}: {summary} ({time.monotonic() - started:.0f} s) {study.warnings}', flush=True)


if __name__ == '__main__':
    main()
