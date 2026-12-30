"""The options of one tile, checked: a rule per option, in one order (RULES). A rule refuses what its option may not be and
leaves out what means nothing on this tile or is what the tile does anyway, so a layout keeps only what someone chose.
What a type may have comes from the catalogue (docs/CATALOGUE.md). tests/test_catalogue.py, tests/test_page_layout.py"""
from copy import deepcopy
import re

import button as button_tile
import calendar_feed
import camera_card
import catalogue
import light_presets
import meter
import text_tile
import tile_icons
import todo_feed
from core.actions import FAVORITE_OWN, FAVORITE_REPEATS, FAVORITE_SHUFFLES, validate_favorite, validate_tap_action
from core.grid import FIRMWARE_MAX_PAGES, is_size, size_columns
from core.plugin_tiles import plugin_entity, plugin_options, PLUGIN_TILE_OPTIONS
from core.tiles import (ACTION_NAME, CLIMATE_LINE_DEFAULT, CLIMATE_LINE_PARTS, CLOCK_SECONDS, CONTROLS, COVER_DRAWN,
                        COVER_TILT_OPEN, DISPLAYS, ENERGY_FLOWS, ENERGY_TILE, is_key, KEY_OPTIONS, LINE_PARTS,
                        LIVE_REFRESH, LOCK_GUARDS, MAP_DOMAINS, MAP_MAX_ENTITIES, MAP_OPTIONS, MAP_OWN, MAP_TILE,
                        NIGHTSTAND, page_target, PICTURE_OPTIONS, plugin_tile, SCROLL_OPTIONS, TILE_BACKGROUNDS,
                        WIDE_ONLY)
from i18n import t

__all__ = ('map_entities', 'TileOptions')

KNOWN = frozenset((
    'tap', 'action', 'display', 'inline', 'controls', 'size', 'icon', 'background', 'history_hours', 'sub', 'refresh',
    'guard', 'tilt_open', 'send_after', 'flow', 'seconds', 'button', 'call_to', 'call_kind', 'takeover', *SCROLL_OPTIONS, *COVER_DRAWN,
    *PICTURE_OPTIONS, *MAP_OWN, *FAVORITE_OWN, *calendar_feed.KEYS, *todo_feed.KEYS, *meter.KEYS, camera_card.OPTION,
    light_presets.OPTION, light_presets.LEVELS, text_tile.OPTION))

# What a built-in card has none of: it draws itself, so it has no face, slider or controls, and most have no second line.
_FACE = ('display', 'inline', 'controls', 'history_hours')
_LINE = ('sub', 'sub_scroll')
LACKS = {
    button_tile.ENTITY: (*_FACE, 'action', 'guard'),
    NIGHTSTAND: (*_FACE, *_LINE),
    MAP_TILE: (*_FACE, *_LINE),
    ENERGY_TILE: (*_FACE, *_LINE),
    # Used today and Solar today open the energy history, so a tap is theirs as well.
    'screen.energy_today': (*_FACE, *_LINE, 'tap', 'action'),
    'screen.solar_today': (*_FACE, *_LINE, 'tap', 'action'),
    text_tile.TEXT_TILE: (*_FACE, *_LINE),
}


def refuse(setting):
    raise ValueError(t('addon.errors.layout.invalid_setting', setting=setting))


def check_look(options):
    """A tile's colour and icon, the same on every tile."""
    if 'background' in options and (not isinstance(options['background'], str) or options['background'] not in TILE_BACKGROUNDS):
        raise ValueError(t('addon.errors.layout.background'))
    if 'icon' in options and not (options['icon'] == 'auto' or tile_icons.known(options['icon'])):
        raise ValueError(t('addon.errors.choose_icon'))


def map_entities(value, own):
    """Who rides along on a map tile, checked: people and device trackers, each once, never the tile's own person, so
    the card never draws more than MAP_MAX_ENTITIES. The list stays in the app (screen_options) and a map is drawn from
    the saved tile alone (manager/maps.py)."""
    # The map tile has no person of its own, so all eight may be chosen.
    if not isinstance(value, list) or len(value) > MAP_MAX_ENTITIES - (0 if own == MAP_TILE else 1):
        raise ValueError(t('addon.errors.layout.map_entities', n=MAP_MAX_ENTITIES))
    for entity in value:
        if not isinstance(entity, str) or not ACTION_NAME.fullmatch(entity) or entity.split('.')[0] not in MAP_DOMAINS \
                or entity == own or value.count(entity) > 1:
            raise ValueError(t('addon.errors.layout.map_entities', n=MAP_MAX_ENTITIES))
    return list(value)


def plugin_tile_options(options, pages=FIRMWARE_MAX_PAGES):
    """A plugin's tile (docs/PLUGINS.md): its plugin decides what it shows; here only the shape of what it keeps."""
    if not isinstance(options, dict) or set(options) - PLUGIN_TILE_OPTIONS:
        raise ValueError(t('addon.errors.layout.unknown_settings'))
    if 'plugin' in options and not plugin_options(options['plugin']):
        refuse('plugin')
    # The entity a plugin tile belongs to (its manifest's `entity`); whether its domain fits is the manifest's.
    if 'plugin_entity' in options and not plugin_entity(options['plugin_entity']):
        refuse('plugin_entity')
    if 'size' in options and not is_size(options['size']):
        refuse('size')
    if 'tap' in options and options['tap'] not in ('auto', 'none'):
        refuse('tap')
    check_look(options)
    kept = deepcopy(options)
    keep_takeover(kept, True)
    # A tap and a hold of someone's choice (docs/BUTTON.md), as on any tile; the plugin has no say in them.
    if 'button' in kept:
        kept['button'] = button_tile.validate_tile(kept['button'], pages, False)
        if 'tap' in kept['button']:
            kept.pop('tap', None)
    return kept


def keep_takeover(options, able):
    """Over the whole page a tile that can takes the page over (core.grid.takes_page), unless it says no: only that no is
    kept, and a smaller tile or one that cannot (`able`) keeps no word of it."""
    if 'takeover' in options and not isinstance(options['takeover'], bool):
        refuse('takeover')
    if options.get('takeover') is not False or not able or options.get('size') != 'full':
        options.pop('takeover', None)


class TileOptions:
    """`tile`: as it came in. `stored`: read from the app's own data. `grid`: the screen's, or None when none is in hand."""

    def __init__(self, tile, stored, grid):
        self.tile, self.stored = tile, stored
        self.entity, self.domain = tile['entity'], tile['entity'].split('.')[0]
        self.pages = grid.pages if grid else FIRMWARE_MAX_PAGES
        options = tile.get('options', {})
        if not isinstance(options, dict) or set(options) - KNOWN:
            raise ValueError(t('addon.errors.layout.unknown_settings'))
        self.options = dict(options)

    def checked(self):
        for rule in self.RULES:
            rule(self)
        return self.options

    # ----- What the rules are made of

    def leave_out(self, *keys):
        for key in keys:
            self.options.pop(key, None)

    def one_of(self, key, allowed):
        if key in self.options and self.options[key] not in allowed:
            refuse(key)

    def default(self, key, value):
        """An option that says what the tile does anyway is not kept."""
        if self.options.get(key) == value:
            self.leave_out(key)

    def by(self, validate, *more):
        """The options as the file of their subject keeps them; what it refuses, it names."""
        try:
            self.options = validate(self.options, *more)
        except ValueError as error:
            raise ValueError(t('addon.errors.layout.invalid_setting', setting=str(error))) from None

    # ----- The options of a type of its own

    def calendar(self):
        """A calendar card's choices (firmware 0.56.0): its calendars, its filters, its look."""
        self.by(calendar_feed.validate) if self.domain == 'calendar' else self.leave_out(*calendar_feed.KEYS)

    def todo(self):
        self.by(todo_feed.validate) if self.domain == 'todo' else self.leave_out(*todo_feed.KEYS)

    def meter(self):
        """A sensor's meter (firmware 0.56.0): its look, its range and its colours; another display keeps none of them."""
        self.by(meter.validate)

    def built_in(self):
        self.leave_out(*LACKS.get(self.entity, ()))
        if self.entity == MAP_TILE:
            self.options['display'] = 'map'
        # The bedside clock is the whole page, always, and the only tile with keys.
        if self.entity == NIGHTSTAND:
            self.options['size'] = 'full'

    def button(self):
        """A button (docs/BUTTON.md) keeps what its tap and hold do, and shows an icon, a name or a second line: at least
        one. Every other tile may have a tap and a hold of someone's choice in the same option, but for a Go to page tile,
        which is its page, the bedside clock and its keys. A tap chosen there is the tile's tap: no other stays."""
        if self.entity != button_tile.ENTITY:
            if 'button' not in self.options:
                return
            if page_target(self.entity) or self.entity == NIGHTSTAND or is_key(self.tile):
                raise ValueError(t('addon.errors.layout.unknown_settings'))
            self.options['button'] = button_tile.validate_tile(self.options['button'], self.pages, self.domain != 'screen')
            if 'tap' in self.options['button']:
                self.leave_out('tap', 'action')
            return
        self.options['button'] = button_tile.validate(self.options.get('button'), self.pages)
        icon, line = self.options.get('icon'), str(self.options.get('sub') or '')
        if not (self.tile.get('name') or (icon and icon != 'auto') or line.startswith('text:')):
            raise ValueError(t('addon.errors.layout.button_empty'))

    def navigation(self):
        """A navigation tile (screen.page_<n>, firmware 0.2.62+) has a name, an icon, a colour and a width; never the page."""
        if page_target(self.entity):
            if self.options.get('size') == 'full':
                raise ValueError(t('addon.errors.layout.navigation_size'))
            self.leave_out(*_FACE)

    def look(self):
        check_look(self.options)

    def key(self):
        """A key takes what a tile of its own takes, but no size, face or control: its clock decides its shape."""
        if is_key(self.tile) and set(self.options) - set(KEY_OPTIONS):
            raise ValueError(t('addon.errors.layout.unknown_settings'))

    def energy_flow(self):
        if self.entity != ENERGY_TILE:
            self.leave_out('flow')
        self.one_of('flow', ENERGY_FLOWS)
        self.default('flow', ENERGY_FLOWS[0])

    def clock_seconds(self):
        """A clock's seconds: stored as true on a face that has them, and nowhere else."""
        if 'seconds' not in self.options:
            return
        if not isinstance(self.options['seconds'], bool):
            refuse('seconds')
        if self.entity != 'screen.clock' or self.options.get('display') not in CLOCK_SECONDS:
            self.leave_out('seconds')
        self.default('seconds', False)

    def template(self):
        """The template tile (firmware 0.58.0, text_tile.py) is its template and nothing else, and a tap does nothing (an
        action needs an entity to aim at, and the tile has none)."""
        if self.entity != text_tile.TEXT_TILE:
            self.leave_out(text_tile.OPTION)
            return
        try:
            self.options[text_tile.OPTION] = text_tile.validate(self.options.get(text_tile.OPTION))
        except ValueError:
            raise ValueError(t('addon.errors.layout.text_template')) from None
        if self.options.get('tap') not in (None, 'none'):
            refuse('tap')

    def size(self):
        if 'size' in self.options and not is_size(self.options['size']):
            refuse('size')

    def takeover(self):
        """A media player over the whole page takes the page over (docs/MEDIA_SHOW.md); a favourite is a key, not a player."""
        keep_takeover(self.options, self.domain == 'media_player' and self.options.get('display') != 'favorite')

    def lock_guard(self):
        """A lock's tile (firmware 0.5.0+) unlocks after a second tap or only locks; no other tile has the choice."""
        self.one_of('guard', LOCK_GUARDS if self.domain == 'lock' else ())
        self.default('guard', 'confirm')

    def cover(self):
        """A cover's slats, open at 100 (Home Assistant's rule, the default) or at 50, and how the cover is drawn
        (docs/COVERS.md). No other tile has these."""
        if 'tilt_open' in self.options:
            self.options['tilt_open'] = str(self.options['tilt_open'])
        for key, values in {'tilt_open': COVER_TILT_OPEN, **COVER_DRAWN}.items():
            self.one_of(key, values if self.domain == 'cover' else ())
            self.default(key, values[0])

    def camera(self):
        """A camera's keys and panel (camera_card.py): no other tile has them, and a default is never stored."""
        if camera_card.OPTION not in self.options:
            return
        try:
            own = camera_card.validate(self.options.pop(camera_card.OPTION))
        except ValueError as error:
            raise ValueError(t('addon.errors.layout.invalid_setting', setting=str(error))) from None
        if own:
            if self.domain != 'camera':
                refuse(camera_card.OPTION)
            self.options[camera_card.OPTION] = own

    def alarm(self):
        """An alarm's code length is the alarm's, set on the Events page (alarm_screens), never a tile's: a layout saved
        while dev had it on the tile drops it."""
        self.leave_out('send_after')

    def presets(self):
        """A light's presets (module light_presets): at most four, each a brightness with a white shade or a colour."""
        self.by(light_presets.validate, self.domain)

    # ----- What every tile has

    def choices(self):
        # A plugin's tap action (docs/PLUGINS.md, plugin:<plugin>.<action>) on any tile: which domains it takes is its
        # manifest's, and a screen without that plugin does nothing on the tap.
        if not plugin_tile(self.options.get('tap')):
            # Every tile's taps and its type's own (run, an automation's alone: firmware 0.7.0+), from the catalogue.
            self.one_of('tap', tuple(catalogue.taps(self.domain)))
        self.one_of('display', ('map',) if self.entity == MAP_TILE else DISPLAYS.get(self.domain, ('standard', 'watch')))
        self.one_of('inline', ('none', 'slider'))

    def second_line(self):
        """The second line of a tile (app 0.2.105): the line the screen works out itself, nothing at all, words of your own,
        or a value of the entity that Home Assistant names. Which values those are is Home Assistant's answer and
        changes with it, so the name is only checked for its shape here; a value that is not there any more simply
        leaves the line to the screen again."""
        sub = self.options.get('sub')
        if sub is None:
            return
        if not isinstance(sub, str) or len(sub.encode()) > 96:
            refuse('sub')
        if sub.startswith('text:'):
            # Words of your own keep the words, not the space around them: a line that starts with a blank is a line that
            # looks indented on the tile, and every other line starts at the same place.
            words = sub[5:].strip()
            sub = f'text:{words}' if words else 'none'
        if sub.startswith('show:') and self.domain in LINE_PARTS:
            sub = self.own_line(sub[5:].split(',') if sub[5:] else [])
        elif sub not in ('auto', 'none') and not re.fullmatch(r'text:.+|attr:[a-z_0-9]+', sub):
            refuse('sub')
        self.options['sub'] = sub
        self.default('sub', 'auto')

    def own_line(self, parts):
        """A thermostat's own line names the parts it says (firmware 0.68.0, tile_controls::climate_tile_line), kept in one
        order; its mode, target and the room's temperature are the line it says without a choice. A water heater's
        reads the same, without what it is doing: Home Assistant does not say that of one."""
        if any(part not in LINE_PARTS[self.domain] for part in parts):
            refuse('sub')
        line = 'show:' + ','.join(part for part in CLIMATE_LINE_PARTS if part in parts)
        return 'auto' if line == CLIMATE_LINE_DEFAULT else line

    def scrolling(self):
        """Whether a name or a second line too wide for its room rolls by (Tile::name_scroll and sub_scroll): on unless
        "off", so only "off" is kept. Older firmware reads neither and ends them in dots."""
        for key in SCROLL_OPTIONS:
            self.one_of(key, ('on', 'off'))
            self.default(key, 'on')

    def wide_faces(self):
        """The five-day strip and the sun path only fit a double-width card (or the whole page)."""
        size = self.options.get('size')
        if self.options.get('display') in WIDE_ONLY and size not in ('wide', 'square', 'full') and size_columns(size) < 2:
            self.options['size'] = 'wide'

    def tap(self):
        """On / off sends <domain>.toggle. Whether Home Assistant offers that for the entity is checked when saving
        (Manager.check_supported, app 0.2.67); the built-in cards have nothing to switch. Perform action (app 0.2.67)
        keeps its action; another tap choice leaves a stale one behind."""
        tap = self.options.get('tap')
        if tap == 'toggle' and self.domain == 'screen':
            raise ValueError(t('addon.errors.layout.no_toggle'))
        if tap != 'action':
            self.leave_out('action')
            return
        if self.domain == 'screen':
            raise ValueError(t('addon.errors.layout.builtin_action'))
        self.options['action'] = validate_tap_action(self.options.get('action'))

    def slider_and_history(self):
        if self.options.get('inline') == 'slider' and not (catalogue.of_type(self.domain) or {}).get('inline'):
            raise ValueError(t('addon.errors.layout.no_mini_slider'))
        hours = self.options.get('history_hours', catalogue.TILE['history_hours'][0])
        if type(hours) is not int or hours not in catalogue.TILE['history_hours']:
            raise ValueError(t('addon.errors.layout.history_hours'))

    def picture(self):
        """A live picture's pace (app 0.2.91) belongs to the live display, and so does how it fills a taller card and
        whether its name is on it (app 0.3.8); another display leaves a stale one behind. A key keeps the last of
        them, for the photo its clock shows."""
        display = self.options.get('display')
        if display == 'live':
            if 'refresh' in self.options and (type(self.options['refresh']) is not int or self.options['refresh'] not in LIVE_REFRESH):
                raise ValueError(t('addon.errors.layout.refresh'))
            self.picture_choices(PICTURE_OPTIONS)
        elif is_key(self.tile) and 'overlay' in self.options:
            self.picture_choices({'overlay': PICTURE_OPTIONS['overlay']})
        elif display == 'map':
            self.map()
        else:
            self.leave_out('refresh', *PICTURE_OPTIONS, *MAP_OWN)

    def picture_choices(self, allowed):
        for key, values in allowed.items():
            self.one_of(key, values)
            self.default(key, values[0])

    def map(self):
        """A map card (app 0.4.33) keeps who rides along and how it frames them, and whether its name is on it. It is drawn
        at its frame's own size and again only when someone moved, so it has no fit and no pace."""
        if 'map' in self.options:
            self.options['map'] = map_entities(self.options['map'], self.entity)
        # Following is the map tile's own: a person's map follows that person and who rides along. Chosen with nobody yet
        # is a map of the zones until someone is added.
        if self.entity != MAP_TILE:
            self.leave_out('follow')
        self.picture_choices({**MAP_OPTIONS, 'overlay': PICTURE_OPTIONS['overlay']})
        self.leave_out('fit', 'refresh')
        self.default('map', [])

    def favorite(self):
        """A favourite (app 0.4.42, firmware 0.24.0) keeps what it plays and on which speaker; another display leaves them
        behind. It plays on a tap, so it has no small slider and no other tap of its own."""
        if self.options.get('display') != 'favorite':
            self.leave_out(*FAVORITE_OWN)
            return
        if 'play' in self.options:
            self.options['play'] = validate_favorite(self.options['play'])
        elif not self.stored:
            raise ValueError(t('addon.errors.layout.favorite_play'))
        speaker = self.options.get('speaker', 'any')
        if not isinstance(speaker, str) or not speaker.strip() or len(speaker.encode()) > 48:
            refuse('speaker')
        self.one_of('shuffle', FAVORITE_SHUFFLES)
        self.one_of('repeat', FAVORITE_REPEATS)
        self.leave_out('inline', 'controls', 'action')
        self.default('tap', 'action')

    def controls(self):
        if self.options.get('display') == 'watch' and self.options.get('inline') == 'slider':
            raise ValueError(t('addon.errors.layout.watch_or_slider'))
        if 'controls' in self.options:
            allowed = ('none', *(key for key, _ in CONTROLS.get(self.domain, ())))
            if not isinstance(self.options['controls'], str) or self.options['controls'] not in allowed:
                raise ValueError(t('addon.errors.layout.no_direct_control'))

    RULES = (calendar, todo, meter, built_in, button, navigation, look, key, energy_flow, clock_seconds, template, size,
             takeover, lock_guard, cover, camera, alarm, presets, choices, second_line, scrolling, wide_faces, tap, slider_and_history,
             picture, favorite, controls)
