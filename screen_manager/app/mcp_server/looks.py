"""The look a new tile gets when nobody says one (docs/MCP.md, "The good version"): the richest card its entity can be that the
free room holds, so "put the lamp on page 2" gives a lamp with its slider where there is room for one, and a plain key where
there is not. What an entity can do and what a screen draws is the catalogue's to say; here is only the order of what we like.

It is the taste of the editor's first layout (docs/AUTO_LAYOUT.md, "Sizes and pages") for tiles somebody asked for by name."""
import asyncio
import math

import catalogue
import core
import picture_question
from mcp_server.presses import GATES, GUARDS

LEFT_OUT = 'Left out: the best look that fits the free room; "single" for a small one.'
# What says a look. A tile that names one of these keeps it; the rest of its look is found around it.
OPTIONS = ('display', 'controls', 'inline')
# {kind: [(columns, rows, the cells the shorter side of the grid has at least, 'controls' or 'display', the ones that will do, the best first)]}, the best
# look first. One cell with nothing on it comes after them all, but for what ONLY has.
LIKED = {
    'light': [(2, 1, 0, 'controls', ('brightness',))],
    'light group': [(2, 2, 4, 'controls', ('brightness_presets', 'brightness')), (2, 1, 0, 'controls', ('brightness',))],
    'light with presets': [(2, 2, 4, 'controls', ('brightness_presets',)), (2, 1, 0, 'controls', ('presets',)), (1, 1, 0, 'controls', ('presets',))],
    'cover': [(2, 2, 4, 'controls', ('position_tilt', 'buttons_tilt')), (2, 1, 0, 'controls', ('position', 'buttons'))],
    'climate': [(2, 2, 4, 'controls', ('setpoint_mode', 'setpoint')), (1, 2, 3, 'controls', ('setpoint_mode', 'setpoint')), (2, 1, 0, 'controls', ('setpoint', 'mode'))],
    'humidifier': [(1, 2, 3, 'controls', ('setpoint_mode', 'setpoint')), (2, 1, 0, 'controls', ('slider', 'setpoint'))],
    'water_heater': [(1, 2, 3, 'controls', ('setpoint_mode', 'setpoint')), (2, 1, 0, 'controls', ('setpoint', 'mode'))],
    'media_player': [(2, 2, 4, 'display', ('cover',)), (2, 2, 4, 'controls', ('volume_playback', 'volume_stepper_playback', 'playback', 'volume', 'volume_stepper')), (2, 1, 0, 'controls', ('playback', 'volume', 'volume_stepper'))],
    'fan': [(2, 1, 0, 'controls', ('speed',))],
    'number': [(2, 1, 0, 'controls', ('slider',))], 'input_number': [(2, 1, 0, 'controls', ('slider',))],
    'select': [(2, 1, 0, 'controls', ('stepper',))], 'input_select': [(2, 1, 0, 'controls', ('stepper',))],
    'timer': [(2, 1, 0, 'controls', ('buttons',))],
    'weather': [(2, 2, 4, 'display', ('forecast', 'hourly')), (2, 1, 0, 'display', ('forecast', 'hourly'))],
    'sun': [(2, 1, 0, 'display', ('sunpath',))],
    'vacuum': [(3, 2, 4, 'controls', ('map_rooms', 'map', 'rooms')), (2, 2, 4, 'controls', ('map_rooms', 'map', 'rooms', 'floor')), (2, 1, 0, 'controls', ('buttons',))],
    'camera': [(2, 2, 3, 'display', ('live',)), (2, 1, 0, 'display', ('live',))], 'image': [(2, 2, 3, 'display', ('live',)), (2, 1, 0, 'display', ('live',))],
    'sensor': [(2, 1, 0, 'display', ('graph',)), (1, 1, 0, 'display', ('meter',))],
    'calendar': [(2, 2, 4, None, ()), (2, 1, 0, None, ())],
    'todo': [(2, 3, 4, None, ()), (2, 2, 3, None, ()), (1, 2, 0, None, ())],
    'alarm_control_panel': [(2, 2, 4, None, ())],
    'screen.clock': [(2, 1, 0, None, ())], 'screen.map': [(2, 2, 3, None, ()), (2, 1, 0, None, ())],
    'screen.energy_today': [(2, 1, 0, None, ())], 'screen.solar_today': [(2, 1, 0, None, ())],
}
# These are nothing in one cell, so they start at their smallest look instead.
ONLY = {'screen.energy': [(2, 2, 0, None, ())], 'screen.text': [(2, 2, 3, None, ()), (2, 1, 0, None, ())]}
# Which grow first where room is short, as the first layout has it (RANKS); a kind that is not here comes last.
FIRST = ('climate', 'light group', 'light', 'media_player', 'weather', 'cover', 'vacuum', 'fan', 'humidifier', 'water_heater', 'camera', 'todo', 'calendar', 'alarm_control_panel')
# What only grows: a meter of it would fill and stay full, and its line only climbs.
COUNTERS = ('total', 'total_increasing')
# The round keys of a light group nobody named any for: bright, evening, late. (brightness, kelvin)
WHITES, DIMMED = ((100, 4000), (60, 2700), (25, 2200)), (100, 60, 25)
ANSWER = 3   # seconds a sensor's history may take
ROOM = {'°C': (10, 30), '°F': (50, 86)}   # the range of a room's temperature


class Looks:
    """`home`: the home; `screen`: the screen the tiles are for."""

    def __init__(self, home, screen):
        manager, inbox = home.manager, home.inbox(screen)
        self.ha, self.manager, self.grid = home.ha, manager, home.grid(screen)
        self.features = getattr(manager.page_senders.get(inbox), 'features', None)
        self.version = manager.firmware_version(inbox, screen)
        self.pictures = bool(picture_question.board_boxes(core.board_of(screen)))
        self.live = 0 if core.is_paper(screen) else manager.live_tiles_of(inbox)
        self.groups = {fact['id'] for fact in home.facts()['entities'] if fact.get('members')}
        self.can, self.blank, self.asks = {}, {}, True

    async def of(self, entity, kind=None):
        """The looks of an entity on this screen, the best first: [{size, and its options}]. The last always has a place where
        a tile of one cell has."""
        kind = kind or self.kind(entity)
        if entity in self.ha.states and entity not in self.can:
            self.can[entity] = await self.ha.capabilities(entity) or {}
        if kind == 'sensor' and entity not in self.blank and self.draws(entity, 'display', 'graph', 1):
            self.blank[entity] = await self.no_line(entity)
        found = []
        for columns, rows, least, option, names in ONLY.get(kind) or LIKED.get(kind, ()):
            size = self.size(columns, rows)
            if size is None or min(self.grid.columns, self.grid.rows) < least:
                continue
            look = {'size': size}
            if option:
                name = next((name for name in names if self.draws(entity, option, name, rows)), None)
                if name is None:
                    continue
                look |= {option: name, **self.more(entity, name, rows)}
            found.append(look)
        return found if kind in ONLY and found else [*found, *([] if any(look['size'] == 'single' for look in found) else [{'size': 'single'}])]

    async def no_line(self, entity):
        """Whether Home Assistant keeps no day of this sensor, so its graph would be a wide card with nothing on it. One that
        does not answer soon is believed to have a line, and the next ones are not asked."""
        if not self.asks:
            return False
        try:
            async with asyncio.timeout(ANSWER):
                lines = await self.ha.statistics({entity}, 24)
                line = lines[entity] if entity in lines else await self.ha.history(entity, 24)
        except Exception:
            self.asks = False
            return False
        return sum(value is not None for value in line or ()) < 2

    def kind(self, entity):
        return 'light group' if entity in self.groups and entity.startswith('light.') else entity if entity.startswith('screen.') else entity.split('.')[0]

    def size(self, columns, rows):
        """The grid's name of a size, or None on a grid without it or one it fills: a whole page is a card of its own."""
        try:
            size = core.event_size('single' if (columns, rows) == (1, 1) else f'{columns}x{rows}', self.grid)
        except ValueError:
            return None
        return None if size == 'full' else size

    def draws(self, entity, option, name, rows):
        """Whether Home Assistant offers it for this entity, a card this high holds it and this screen draws it as it is."""
        domain, can = entity.split('.')[0], self.can.get(entity) or {}
        state = self.ha.states.get(entity) or {}
        attributes = state.get('attributes') or {}
        group = 'controls' if option == 'controls' else 'displays'
        item = catalogue.option(domain, group, name)
        if not item or name not in (can.get(group) or ()) or not catalogue.screen_holds(item.get('screen'), self.features, self.version, self.pictures):
            return False
        if option == 'controls':
            if entity.startswith(GUARDS) or attributes.get('device_class') in GATES:
                return False   # what opens the house keeps its keys on its card, a touch further
            return item.get('rows', 1) <= rows and catalogue.device_holds(domain, name, entity, self.manager.device_has) \
                and catalogue.drawable(domain, name, attributes, self.features) == name
        if name == 'live':
            return self.pictures and self.live != 0
        if name == 'graph' and self.blank.get(entity):
            return False
        if domain == 'sensor':
            return number(state.get('state')) is not None and attributes.get('state_class') not in COUNTERS and \
                bool(attributes.get('unit_of_measurement') or attributes.get('state_class'))
        return catalogue.drawn_display(domain, name, self.features) == name

    def more(self, entity, name, rows):
        """What goes with a look: a player's keys over its album cover, a light group's presets, a meter's kind and range."""
        state = self.ha.states.get(entity) or {}
        attributes = state.get('attributes') or {}
        if name == 'cover' and entity.startswith('media_player.'):
            keys = next((one for one in ('volume_playback', 'volume_stepper_playback', 'playback', 'volume', 'volume_stepper') if self.draws(entity, 'controls', one, rows)), None)
            return {'controls': keys} if keys else {}
        if name == 'brightness_presets':
            return {'presets': presets(attributes)}
        return self.meter(attributes, number(state.get('state'))) if name == 'meter' else {}

    @staticmethod
    def meter(attributes, value):
        """The kind and the range a meter starts with (web/src/model/sensor-look.ts)."""
        kind, unit = attributes.get('device_class'), attributes.get('unit_of_measurement')
        meter = 'bar' if kind == 'battery' else 'tape' if kind == 'temperature' else 'ring' if unit == '%' else 'bar'
        ends = None if unit == '%' else around(value, ROOM.get(unit) if kind == 'temperature' else None)
        return {'meter': meter, **({'min': ends[0], 'max': ends[1]} if ends else {})}

    async def ladder(self, data):
        """The looks a tile of a tool may take, the best first, with what it says itself left as it is."""
        entity, size = data['entity'], data.get('size')
        looks = await self.of(entity, 'light with presets' if data.get('presets') and entity.startswith('light.') else None)
        # What it says itself stays, whatever look is found: a look only adds.
        looks = [{key: value for key, value in look.items() if key == 'size' or data.get(key) is None} for look in looks]
        if any(data.get(key) is not None for key in OPTIONS):
            # A control or a face somebody chose may have a larger card; at the least the one the app gives it by itself.
            plain = data.get('controls') in (None, 'none') and data.get('display') in (None, 'standard', 'watch', 'meter')
            return [] if plain or size is not None else [*({'size': look['size']} for look in looks if look['size'] != 'single'), {}]
        if size is None:
            return looks
        try:
            columns, rows = self.grid.dimensions(core.event_size(size, self.grid))
        except ValueError:
            return []   # refused with its reason when the tile is made
        if (columns, rows) == (self.grid.columns, self.grid.rows):
            return []
        fits = (look for look in looks if all(mine <= given for mine, given in zip(self.grid.dimensions(look['size']), (columns, rows))))
        look = next(fits, {})
        return [{key: value for key, value in look.items() if key != 'size'}]


def number(state):
    try:
        value = float(state)
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def presets(attributes):
    """The round keys a light starts with: whites within its own range, or brightnesses alone for one that only dims."""
    if 'color_temp' not in (attributes.get('supported_color_modes') or ()):
        return [{'brightness': brightness} for brightness in DIMMED]
    low, high = (number(attributes.get(key)) or other for key, other in (('min_color_temp_kelvin', 2000), ('max_color_temp_kelvin', 6500)))
    return [{'brightness': brightness, 'kelvin': int(min(max(kelvin, low), high))} for brightness, kelvin in WHITES]


def around(value, room=None):
    """The ends of a meter: a room's temperatures widened to hold the value, else from 0 to a round number past it."""
    if room:
        return min(room[0], math.floor(value / 5) * 5), max(room[1], math.ceil(value / 5) * 5)
    if value == 0:
        return 0, 100
    step = 10 ** math.floor(math.log10(abs(value)))
    past = next(times * step for times in (1, 2, 5, 10) if times * step >= abs(value))
    past = round(past, 6) if past < 1 else int(past)
    return (0, past) if value > 0 else (-past, 0)


def own(tiles):
    """The tiles of a call as objects of their own, for dress to change."""
    return [dict(tile) if isinstance(tile, dict) else {'entity': tile} for tile in tiles or ()]


async def dress(home, wanted, tiles, edit):
    """Give the `tiles` (own; the very objects `edit` puts on a draft) the best look that still fits, in place: every tile in its
    plainest first, then kind by kind a step up while the whole change still holds, all of one kind alike. One with an id was on
    a screen before and stays what it was. Nothing is saved here."""
    tiles = [tile for tile in tiles if tile.get('id') is None]
    screen = home.screen(wanted)
    looks = Looks(home, screen)
    kinds, plain = {}, []
    for tile in tiles:
        entity = tile.get('entity')
        ladder = await looks.ladder(tile) if isinstance(entity, str) and (entity in home.ha.states or entity in LIKED or entity in ONLY) else []
        if ladder:
            put_on(tile, ladder[-1])
            plain.append((tile, ladder[-1]))
            if len(ladder) > 1:
                kinds.setdefault((looks.kind(entity), repr(ladder)), (ladder, []))[1].append(tile)
    # A tile of the console or the sidebar has the look of that place: none of a card's.
    seated = in_places(home, screen, edit)
    for tile, look in plain:
        if id(tile) in seated:
            take_off(tile, look)
    kinds = {key: (ladder, left) for key, (ladder, mine) in kinds.items() if (left := [tile for tile in mine if id(tile) not in seated])}
    order = sorted(kinds.items(), key=lambda kind: FIRST.index(kind[0][0]) if kind[0][0] in FIRST else len(FIRST))
    if not order or not holds(home, screen, edit):
        return
    now = {key: len(ladder) - 1 for key, (ladder, _) in order}
    for step in range(1, max(len(ladder) for _, (ladder, _) in order)):
        for key, (ladder, mine) in order:
            at = len(ladder) - 1 - step
            if at < 0:
                continue
            await asyncio.sleep(0)   # every screen of the house waits for this loop
            for tile in mine:
                take_off(tile, ladder[now[key]])
                put_on(tile, ladder[at])
            if holds(home, screen, edit):
                now[key] = at
                continue
            for tile in mine:
                take_off(tile, ladder[at])
                put_on(tile, ladder[now[key]])


def put_on(tile, look):
    tile.update(look)


def take_off(tile, look):
    for key in look:
        tile.pop(key, None)


def in_places(home, screen, edit):
    """The tiles of a change, by their id(), that go into a console or a sidebar."""
    try:
        draft = home.draft(screen)
        edit(draft)
    except ValueError:
        pass   # refused with its reason when the change is made
    return draft.placed


def holds(home, screen, edit):
    """Whether the change could be made as it is now."""
    try:
        draft = home.draft(screen)
        edit(draft)
        draft.document(home.sections(screen))
        return True
    except ValueError:
        return False

