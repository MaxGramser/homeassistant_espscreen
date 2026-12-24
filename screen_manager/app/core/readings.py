"""What a tile of each type says beyond its state: small, pre-computed values the firmware cannot derive itself. A row per
type (Readings.OF); what takes more than a few lines has a file of its own."""
import math

import tile_icons
from core.device_readings import cover_related, device_power, vacuum_extras
from core.media_readings import media_extras
from core.moments import epoch, local_clock
from core.tiles import ENERGY_TILE
from core.weather_readings import daylight, weather_extras
from drawn_text import short

def lock_extras(entry):
    """What a lock's card needs beside its attributes (firmware 0.5.0+): `dc` 1 when Home Assistant keeps a default code in
    the entity's registry options (`options.lock.default_code`; it then fills the code in itself and the screen asks for
    none, as Home Assistant's own lock dialog does). The code itself never leaves Home Assistant."""
    options = (entry or {}).get('options') if isinstance(entry, dict) else None
    lock = options.get('lock') if isinstance(options, dict) else None
    return {'dc': 1} if isinstance(lock, dict) and isinstance(lock.get('default_code'), str) and lock['default_code'] else {}


def alarm_extras(state, entry):
    """What an alarm panel's card needs beside its attributes (firmware 0.3.3+): `dc` 1 when Home Assistant keeps a default
    code in the entity's registry options (it then fills the code in itself and the screen asks for none, as Home
    Assistant's own dialogs do; the code itself never leaves Home Assistant), and during an exit or entry delay the moment
    it ends (`ae`, epoch) and its length (`ad`, seconds), where the integration reports it (Alarmo's `delay` attribute)."""
    result = {}
    options = (entry or {}).get('options') if isinstance(entry, dict) else None
    panel = options.get('alarm_control_panel') if isinstance(options, dict) else None
    if isinstance(panel, dict) and isinstance(panel.get('default_code'), str) and panel['default_code']:
        result['dc'] = 1
    state = state if isinstance(state, dict) else {}
    delay = (state.get('attributes') or {}).get('delay')
    if state.get('state') in ('arming', 'pending') and isinstance(delay, (int, float)) and not isinstance(delay, bool) \
            and math.isfinite(delay) and 0 < delay <= 86400:
        start = epoch(state.get('last_changed'))
        if start:
            result['ae'] = start + int(delay)
            result['ad'] = int(delay)
    return result


def extras(tile, states, forecast=None, tz=None, hourly=None, **house):
    """What `tile` says beyond its state, or None. `house`: what else the app holds of the home (the arguments of
    Readings), each left out when it has none."""
    return Readings(tile, states, forecast, tz, hourly, **house).read()


class Readings:
    """`device` and `entries`: Home Assistant's registry, of the tile's device and by entity. `words`, `icon_of`,
    `device_name`: its names, for a light's effects page. `energy`, `home_name`, `energy_labels`: its Energy settings,
    for the energy card. `week`: this screen draws the week of a weather tile."""

    def __init__(self, tile, states, forecast=None, tz=None, hourly=None, now=None, device=None, entries=None, words=None,
                 icon_of=None, device_name=None, energy=None, home_name='', week=False, energy_labels=None):
        self.tile, self.states = tile, states
        self.entity, self.domain = tile['entity'], tile['entity'].split('.')[0]
        self.display = (tile.get('options') or {}).get('display')
        self.state = states.get(self.entity, {})
        self.attrs = self.state.get('attributes', {})
        self.forecast, self.hourly, self.now, self.tz, self.week = forecast, hourly, now, tz, week
        self.device, self.entries = device, entries
        self.words, self.icon_of, self.device_name = words, icon_of, device_name
        self.energy, self.home_name, self.energy_labels = energy, home_name, energy_labels

    def read(self):
        if self.entity == ENERGY_TILE:
            return self.energy_flow()
        if self.entity == 'screen.clock' and self.display == 'sun':
            # The clock's sun face (the clock library, firmware 0.60.0+).
            return self.sunlight(daylight(self.states, self.tz))
        if self.display == 'map':
            return self.map_mark()
        of = self.OF.get(self.domain)
        return of(self) if of else None

    @staticmethod
    def sunlight(light):
        return light if any(light.values()) else None

    def energy_flow(self):
        """The house's power, split for the energy card by Home Assistant's Energy settings."""
        import energy_flow
        glyph = lambda icon: tile_icons.GLYPHS.get(icon[4:]) if isinstance(icon, str) and icon.startswith('mdi:') else None
        return energy_flow.payload(self.energy or {}, self.states, glyph, self.home_name, self.energy_labels)

    def map_mark(self):
        """A map card carries only its movement mark (app 0.4.33): the screen asks for a new picture when it changes, so
        nothing polls and no place goes out (map_card.fingerprint)."""
        import map_card
        return {'mk': map_card.fingerprint(self.tile, self.states, self.entries)}

    def light(self):
        """The effects page (app 0.2.83): the select and number entities of the light's device, named as Home Assistant
        names them; the effect itself travels as the `effect` attribute."""
        import light_effects
        return light_effects.rows(self.entity, self.device, self.states, self.entries, self.words, self.icon_of,
                                  self.device_name) or None

    def vacuum(self):
        return vacuum_extras(self.tile, self.states, self.device)

    def cover(self):
        """Its battery, and today's sunrise and sunset: a cover's window shows the light outside (docs/COVERS.md). A screen
        without the window reads past them."""
        light = daylight(self.states, self.tz)
        return {**device_power(self.attrs, cover_related(self.entity, self.device, self.states), self.states),
                **(light if all(light.values()) else {})} or None

    def player(self):
        return media_extras(self.attrs)

    def weather(self):
        return weather_extras(self.tile, self.states, self.forecast, self.hourly, self.tz, self.now, self.week)

    def last_time(self):
        """When a scene, a button or an image last changed: the time is its state."""
        return self.last(self.state.get('state'))

    def last_run(self):
        return self.last(self.attrs.get('last_triggered'))

    @staticmethod
    def last(value):
        moment = epoch(value)
        return {'last': moment} if moment else None

    def automation(self):
        """When it last ran, and whether its actions run right now: Home Assistant counts the runs in `current`."""
        running = isinstance(self.attrs.get('current'), int) and self.attrs['current'] > 0
        return {**(self.last_run() or {}), **({'run': True} if running else {})} or None

    def sun(self):
        return self.sunlight({'rise': local_clock(self.attrs.get('next_rising'), self.tz),
                              'set': local_clock(self.attrs.get('next_setting'), self.tz)})

    def timer(self):
        end = epoch(self.attrs.get('finishes_at'))
        return {**({} if end is None else {'end': end}),
                **{key: short(self.attrs[name], 16) for key, name in (('dur', 'duration'), ('rem', 'remaining'))
                   if isinstance(self.attrs.get(name), str)}} or None

    OF = {'light': light, 'vacuum': vacuum, 'cover': cover, 'media_player': player, 'weather': weather, 'scene': last_time,
          'button': last_time, 'input_button': last_time, 'image': last_time, 'script': last_run, 'automation': automation,
          'sun': sun, 'timer': timer}
