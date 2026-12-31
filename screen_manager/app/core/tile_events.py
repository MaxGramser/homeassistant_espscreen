"""A tile added, removed, moved or put in order by a Home Assistant event (docs/PAGES.md)."""
import json
import re

import button as button_tile
import calendar_feed
import meter
import todo_feed
from i18n import t
from core.grid import DEFAULT_GRID, packed_slots, span_of, span_offered, tile_size, TILE_SIZES_ON_SCREEN
from core.tiles import BUILTIN, CLOCK_DEFAULT_DISPLAY, entity_id, is_key, KEY_HOLDERS, page_target, placed, WIDE_ONLY


# ----- Tiles from a Home Assistant event (app 0.2.51) -----
# Claude in Home Assistant, or any automation, can put something on a screen without opening the editor:
# it fires one of these events and the app changes that screen's layout, with the same validation and the
# same push. The app answers with TILE_RESULT_EVENT, and publishes every layout as a sensor
# (layout_snapshot) so an assistant can see what is where before it changes anything.
TILE_EVENTS = {'esp_screens_add_tile': 'add', 'esp_screens_remove_tile': 'remove',
               'esp_screens_move_tile': 'move', 'esp_screens_order_tiles': 'order'}
TILE_RESULT_EVENT = 'esp_screens_tile_result'

# What an event may set on a tile: the editor's own settings, with `color` as a friendlier name for the
# pastel background.
TILE_EVENT_OPTIONS = {'size': 'size', 'controls': 'controls', 'display': 'display', 'icon': 'icon',
                      'color': 'background', 'background': 'background', 'tap': 'tap', 'inline': 'inline',
                      'history_hours': 'history_hours', 'refresh': 'refresh', 'fit': 'fit', 'overlay': 'overlay',
                      # Whether a name or a second line too wide for its room rolls by: "off" ends it in dots.
                      'name_scroll': 'name_scroll', 'sub_scroll': 'sub_scroll',
                      # Where a cover's slats stand open: 100 (Home Assistant's rule) or 50.
                      'tilt_open': 'tilt_open',
                      # How a cover is drawn: its kind (curtain, shade, blind, ...), the edge it closes from (sides, left,
                      # right, top, bottom), its style (flat, window, real) and the colour of its cloth.
                      'cover_kind': 'cover_kind', 'closes': 'closes', 'cover_look': 'cover_look', 'fabric': 'fabric',
                      # A light's presets: a list of at most four, each {"b": 1-100} with "k" kelvin or "h" and "s".
                      'presets': 'presets',
                      # Whether the presets show their brightness on their discs (off unless asked).
                      'preset_levels': 'preset_levels',
                      # How a map frames its people (app 0.4.33); who is on it is the editor's.
                      'framing': 'framing', 'distance': 'distance',
                      # A favourite (app 0.4.42): what it plays, as Home Assistant's library names it, and on which speaker.
                      'play': 'play', 'speaker': 'speaker',
                      # Its own shuffle and repeat (app 0.4.84).
                      'shuffle': 'shuffle', 'repeat': 'repeat',
                      # How the energy card shows power along a line: dots or lines.
                      'flow': 'flow',
                      # Whether a clock tile shows its seconds, on a face that has them: true or false.
                      'seconds': 'seconds',
                      # A calendar card (firmware 0.56.0): its calendars, filters and look (calendar_feed.validate).
                      **{key: key for key in calendar_feed.KEYS},
                      # A to-do card: its order and what it shows and offers (todo_feed.validate).
                      **{key: key for key in todo_feed.KEYS},
                      # A sensor's meter (firmware 0.56.0): its look, its range and its colours (meter.validate).
                      **{key: key for key in meter.KEYS},
                      # A button (docs/BUTTON.md): what its tap and hold do and how it looks (button.validate), and its
                      # second line in words of its own.
                      'button': 'button', 'line': 'sub'}
TILE_SIZES = {'full': 'full', 'fullscreen': 'full', 'full screen': 'full', 'full-screen': 'full', 'page': 'full', 'whole page': 'full',
              'wide': 'wide', 'double': 'wide', 'large': 'wide', 'big': 'wide',
              'single': 'single', 'small': 'single', 'normal': 'single', 'tall': 'tall', 'high': 'tall', 'square': 'square'}


def loose(text):
    """A name as people write it: case, spaces, dashes and underscores don't matter."""
    return re.sub(r'[\s_-]+', ' ', str(text or '')).strip().casefold()


def match_screen(screens, wanted, layouts=None):
    """The screen an event means: by its device name, the name Home Assistant shows, or its title.
    With one screen paired, an event doesn't have to name it."""
    listing = ', '.join(sorted(screen['name'] for screen in screens)) or t('addon.errors.events.none_paired')
    if not loose(wanted):
        if len(screens) == 1:
            return screens[0]
        raise ValueError(t('addon.errors.events.name_the_screen', screens=listing))
    key = loose(wanted)
    def names(screen):
        title = (layouts or {}).get(screen['id'], {}).get('title', '')
        return [loose(value) for value in (screen.get('node'), screen.get('name'), screen.get('device'), title, screen.get('area')) if value]
    found = [s for s in screens if key in names(s)] or [s for s in screens if any(key in name for name in names(s))]
    if not found:
        raise ValueError(t('addon.errors.events.no_such_screen', name=wanted, screens=listing))
    if len(found) > 1:
        raise ValueError(t('addon.errors.events.several_screens', name=wanted, screens=', '.join(sorted(s['name'] for s in found))))
    return found[0]


def occupied_cells(tiles, skip=None, grid=DEFAULT_GRID):
    cells = set()
    for tile in tiles:
        if tile is skip or 'slot' not in tile:
            continue
        cells.update(grid.footprint(tile['slot'], tile_size(tile)))
    return cells


def free_slot(tiles, size, page=None, skip=None, grid=DEFAULT_GRID):
    """The first cell a tile of this size fits in, on `page` or anywhere; None when there is no room."""
    cells = occupied_cells(tiles, skip, grid)
    size = 'wide' if size is True else size
    first = 0 if page is None else page * grid.slots
    last = grid.max_slots if page is None else min(grid.max_slots, first + grid.slots)
    for slot in range(first, last):
        if size == 'full' and slot % grid.slots:
            continue
        if not grid.fits(slot, size):
            continue
        if not set(grid.footprint(slot, size)) & cells:
            return slot
    return None


def place_tile(tile, tiles, page=None, slot=None, grid=DEFAULT_GRID):
    """Give a tile its cell: the one asked for when it is free, else the first free one (on `page`)."""
    size = tile_size(tile)
    if slot is not None:
        if size == 'full':
            slot = grid.page_start(slot)
        elif size in ('wide', 'square') and not grid.wide_fits(slot):
            # The last column has no cell beside it: the tile starts one column earlier, in the same row.
            slot -= 1
        if not grid.fits(slot, size):
            raise ValueError(t('addon.errors.layout.position'))
        wanted = set(grid.footprint(slot, size))
        taken = next((t for t in tiles if t is not tile and 'slot' in t and wanted & set(grid.footprint(t['slot'], tile_size(t)))), None)
        if taken:
            raise ValueError(t('addon.errors.events.spot_taken', entity=taken['entity']))
        tile['slot'] = slot
        return
    free = free_slot(tiles, size, page, skip=tile, grid=grid)
    if free is None:
        if size == 'full':
            raise ValueError(t('addon.errors.events.page_not_empty', page=page + 1) if page is not None
                             else t('addon.errors.events.no_empty_page'))
        raise ValueError(t('addon.errors.events.page_full', page=page + 1) if page is not None else t('addon.errors.events.no_room'))
    tile['slot'] = free


def _json_or_text(value):
    """A value an event may write as JSON text (a template renders to text): the object it says, or the text itself."""
    if isinstance(value, str):
        try:
            return json.loads(value)
        except ValueError:
            return value
    return value


def tile_options(data, current=None, entity=None):
    """The settings an event asks for, on top of what the tile already has. A direct control, a forecast
    and a sun path only fit a double-width card, so they widen the tile themselves."""
    options = dict(current or {})
    for key, name in TILE_EVENT_OPTIONS.items():
        if key not in data or data[key] in (None, ''):
            continue
        value = data[key]
        if name in ('history_hours', 'refresh'):
            options[name] = int(value) if str(value).isdigit() else value
        elif name == 'size':
            options[name] = TILE_SIZES.get(loose(value), str(value))
        elif name == 'play':
            # What a favourite plays is an object, as the editor stores it (validate_favorite checks it).
            options[name] = value
        elif name == 'button':
            # A button's presses and look: an object, or that object written as JSON (button.validate checks it).
            options[name] = _json_or_text(value)
        elif key == 'line':
            # Words of the button's own under its name, as the editor's second line keeps them.
            options[name] = f'text:{value}'
        elif name == 'presets':
            # A light's presets: a list, or that list written as JSON (light_presets.validate checks it).
            if isinstance(value, str):
                try:
                    value = json.loads(value)
                except ValueError:
                    pass
            options[name] = value
        elif name in ('preset_levels', 'seconds'):
            options[name] = value if isinstance(value, bool) else loose(value) in ('true', 'yes', 'on', '1')
        elif name in ('calendars', 'places', 'words', 'hide_words'):
            # A calendar card's lists (firmware 0.56.0): a list, or words split at commas as people write them.
            options[name] = [str(v).strip() for v in (value if isinstance(value, list) else str(value).split(','))]
        elif name == 'hours':
            # A calendar week's hours: two numbers, as a list or written "8-18".
            parts = value if isinstance(value, list) else re.split(r'\s*[-–,]\s*', str(value).strip())
            options[name] = [int(p) if str(p).strip().isdigit() else p for p in parts]
        elif name in ('all_day', 'tentative', 'private', 'week_numbers', 'todo_completed', 'todo_due', 'todo_add', 'todo_suggest', 'todo_clear'):
            options[name] = value if isinstance(value, bool) else loose(value) in ('true', 'yes', 'on', '1')
        elif name in ('ahead', 'soon'):
            options[name] = int(value) if str(value).strip().isdigit() else value
        elif name in ('min', 'max', 'segments'):
            # A meter's range and its count of colours: numbers, as people write them ("21,5" as well).
            try:
                number = float(str(value).strip().replace(',', '.'))
                options[name] = int(number) if number.is_integer() else number
            except ValueError:
                options[name] = value
        elif name in ('colors', 'thresholds'):
            # A meter's colours and the thresholds between them: a list, or written with commas ("green, orange, red").
            parts = value if isinstance(value, list) else [p for p in re.split(r'\s*[,;]\s*', str(value).strip()) if p]
            if name == 'thresholds':
                parts = [float(p) if isinstance(p, str) and re.fullmatch(r'-?\d+(\.\d+)?', p) else p for p in parts]
            options[name] = [str(p).strip() for p in parts] if name == 'colors' else parts
        else:
            options[name] = str(value).strip()
    # Perform action (app 0.2.67): `action` names Home Assistant's action and `data` its fields; the tap follows.
    if data.get('action') not in (None, ''):
        options['action'] = {'action': str(data['action']).strip(), **({'data': data['data']} if isinstance(data.get('data'), dict) and data['data'] else {})}
        if data.get('tap') in (None, ''):
            options['tap'] = 'action'
    # A tap named in the event takes the place of the one someone chose for the tile in `button` (docs/BUTTON.md); its hold
    # stays. The two named together are the event's own business, and there `button` wins (option_rules.button).
    if data.get('button') in (None, '') and any(data.get(key) not in (None, '') for key in ('tap', 'action')) and \
            isinstance(options.get('button'), dict) and 'tap' in options['button'] and entity != button_tile.ENTITY:
        options['button'] = {key: value for key, value in options['button'].items() if key == 'hold'} or None
    if (options.get('controls', 'none') != 'none' or options.get('display') in WIDE_ONLY) and options.get('size') not in ('tall', 'square', 'full') and span_of(options.get('size')) is None:
        options['size'] = 'wide'
    return {key: value for key, value in options.items() if value not in (None, '')}


EVENT_SPAN = re.compile(r'^([1-9])\s*[x×*]\s*([1-9])$')


def sizes_of(grid):
    """Every size this grid takes: the names that fit it, then its spans (app 0.4.32)."""
    names = ['single', 'wide', *(['tall'] if grid.rows > 1 else []), *(['square'] if grid.rows > 1 and grid.columns > 1 else []), 'full']
    return names + [f'{c}x{r}' for r in range(1, grid.rows + 1) for c in range(1, grid.columns + 1) if span_offered(c, r, grid)]


def event_size(size, grid=DEFAULT_GRID):
    """The size an event asks for on this grid (app 0.4.32): a name, or columns x rows as "3x2". A rectangle a name
    already says is that name ("2x2" is square, the whole grid full); one the grid does not take is refused, naming
    the sizes it does take."""
    if size in TILE_SIZES_ON_SCREEN:
        return size  # where it goes is checked when it is placed
    found = EVENT_SPAN.match(loose(size))
    if found:
        columns, rows = int(found[1]), int(found[2])
        if (columns, rows) == (grid.columns, grid.rows):
            return 'full'
        named = {(1, 1): 'single', (2, 1): 'wide', (1, 2): 'tall', (2, 2): 'square'}.get((columns, rows))
        if named and columns <= grid.columns and rows <= grid.rows:
            return named
        if span_offered(columns, rows, grid):
            return f'{columns}x{rows}'
    raise ValueError(t('addon.errors.events.size', size=size, sizes=', '.join(sizes_of(grid))))


def event_page(data, grid=DEFAULT_GRID):
    """The page an event names, counted from one as people do; None when it doesn't name one."""
    page = data.get('page')
    if page in (None, ''):
        return None
    if not str(page).strip().isdigit() or not 1 <= int(page) <= grid.pages:
        raise ValueError(t('addon.errors.events.page_range', last=grid.pages))
    return int(page) - 1


# A page's own id, as the page document keeps it and every page message carries it (page_layout.PAGE_ID).
EVENT_PAGE_ID = re.compile(r'[0-9a-f]{16}\Z')


def event_page_ids(data, ids):
    """An event's data with every page it names by id (`page`, `from_page`: the sixteen hex characters of the layout
    sensor's `page_list`) turned into that page's number, which is what the event's own rules read. `ids` are the
    screen's page ids in order. An id that is no page of the screen is refused, never taken for another page."""
    out = dict(data)
    for key in ('page', 'from_page'):
        word = str(data.get(key) or '').strip().lower()
        if EVENT_PAGE_ID.fullmatch(word):
            if word not in ids:
                raise ValueError(t('addon.errors.events.page_gone', id=word))
            out[key] = list(ids).index(word) + 1
    # A button's tap and hold go to a page by its id too (docs/BUTTON.md): the number it has now, the same way.
    button = _json_or_text(data.get('button'))
    if isinstance(button, dict):
        button = dict(button)
        for press in button_tile.PRESSES:
            item = button.get(press)
            word = str(item.get('page') or '').strip().lower() if isinstance(item, dict) else ''
            if EVENT_PAGE_ID.fullmatch(word):
                if word not in ids:
                    raise ValueError(t('addon.errors.events.page_gone', id=word))
                button[press] = {**item, 'page': list(ids).index(word) + 1}
        out['button'] = button
    return out


def event_column(value, grid):
    """The column an event names, counted from 1: a number, or `left` and `right` for the first and the last (and
    `middle` on a screen with an odd number of columns), as the layout sensor names them."""
    word = loose(value)
    if word in ('left', 'first'):
        return 1
    if word in ('right', 'last'):
        return grid.columns
    if word in ('middle', 'centre', 'center') and grid.columns % 2:
        return grid.columns // 2 + 1
    if word.isdigit() and 1 <= int(word) <= grid.columns:
        return int(word)
    raise ValueError(t('addon.errors.events.column') if grid.columns == 2
                     else t('addon.errors.events.column_range', last=grid.columns))


def event_slot(data, page, grid=DEFAULT_GRID):
    """An exact spot: `slot` as the editor counts it, or `row` and `column` within a page."""
    if data.get('slot') not in (None, ''):
        if not str(data['slot']).strip().isdigit() or not 0 <= int(data['slot']) < grid.max_slots:
            raise ValueError(t('addon.errors.events.spot_range', last=grid.max_slots - 1))
        return int(data['slot'])
    if data.get('row') in (None, '') and data.get('column') in (None, ''):
        return None
    if page is None:
        raise ValueError(t('addon.errors.events.row_needs_page'))
    row = str(data.get('row', 1)).strip()
    if not row.isdigit() or not 1 <= int(row) <= grid.rows:
        raise ValueError(t('addon.errors.events.row_range', last=grid.rows))
    column = event_column(data.get('column') or 'left', grid)
    return grid.slot_at(page, int(row), column)


def page_of(tile, grid=DEFAULT_GRID):
    return grid.page_of(tile.get('slot', 0))


def copies_of(tiles, entity):
    """The tiles of one entity in slot order: one, or several copies (a navigation tile from firmware 0.2.65, any
    entity from 0.16.0)."""
    return sorted((tile for tile in tiles if tile['entity'] == entity), key=lambda tile: tile.get('slot', 0))


def pick_copy(found, page=None, slot=None, grid=DEFAULT_GRID):
    """The copy an event means: the one covering `slot`, else the first on `page`, else the first; None when none is
    there. An event that doesn't say which acts on the first (app 0.2.78)."""
    if slot is not None:
        return next((tile for tile in found if 'slot' in tile and slot in grid.footprint(tile['slot'], tile_size(tile))), None)
    if page is not None:
        return next((tile for tile in found if page_of(tile, grid) == page), None)
    return found[0] if found else None


def event_source(data, grid=DEFAULT_GRID):
    """(page, slot) of the copy a move event means: `from_page` counted from one, or `from_slot`; None when not named."""
    page = event_page({'page': data.get('from_page')}, grid)
    slot = event_slot({'slot': data.get('from_slot')}, None, grid)
    return (grid.page_of(slot) if slot is not None else page), slot


def not_there(entity, page, slot):
    """The answer to an event that named a place where the tile isn't: "... is not on spot 12" or "... on page 3"."""
    if slot is not None:
        return t('addon.errors.events.not_on_spot', entity=entity, slot=slot)
    return t('addon.errors.events.not_on_page', entity=entity, page=page + 1)


def pack_page(tiles, page, grid=DEFAULT_GRID):
    """Give these tiles the cells of one page, in the order they are in."""
    if len(tiles) > 1 and any(tile_size(tile) == 'full' for tile in tiles):
        raise ValueError(t('addon.errors.events.full_page_alone', page=page + 1))
    for tile, slot in zip(tiles, grid.pack(tiles)):
        if slot >= grid.slots:
            raise ValueError(t('addon.errors.events.does_not_fit', page=page + 1))
        tile['slot'] = page * grid.slots + slot


def run_tile_event(layout, action, data, repeat_pages=False, grid=DEFAULT_GRID, repeat_entities=False):
    """run_tile_event for the placed tiles; the keys of a bedside clock stay where they are (app 0.4.12). An event acts
    on the placed tiles of its entity; one whose entity is only a key may remove that key, like any tile, and cannot
    move it, since a key has no cell: the editor puts them under their clock. Adding such an entity puts a tile of its
    own on the screen when the firmware takes an entity twice (`repeat_entities`, 0.16.0+)."""
    keys = [dict(tile) for tile in layout.get('tiles', []) if is_key(tile)]
    entity = str(data.get('entity') or '').strip()
    key = next((tile for tile in keys if tile['entity'] == entity), None)
    if key is not None and not any(tile['entity'] == entity for tile in placed(layout.get('tiles', []))):
        if action == 'remove':
            tiles = list(layout['tiles'])
            tiles.remove(key)
            return {**layout, 'tiles': tiles}, key
        if action != 'add' or not repeat_entities:
            raise ValueError(t('addon.errors.events.key_stays', entity=entity))
    result, found = run_placed_event({**layout, 'tiles': placed(layout.get('tiles', []))}, action, data, repeat_pages, grid,
                                     repeat_entities)
    # A key whose clock went goes with it.
    there = {tile['entity'] for tile in result['tiles']}
    result['tiles'] = result['tiles'] + [tile for tile in keys if tile['in'] in there]
    return result, found


def run_placed_event(layout, action, data, repeat_pages=False, grid=DEFAULT_GRID, repeat_entities=False):
    """(layout, tile): the layout after one tile event and the tile it placed, changed, moved or removed (None for an
    order), on the screen's own grid. Raises ValueError with the sentence the log and the answer show."""
    event = TileEvent(layout, data, grid, repeat_pages, repeat_entities)
    found = {'order': event.order, 'remove': event.remove, 'move': event.move}.get(action, event.add)()
    return {**{key: value for key, value in layout.items() if key != 'tiles'}, 'tiles': event.tiles}, found


class TileEvent:
    """An event on the placed tiles of one screen.

    An entity can be on a screen more than once when its firmware takes that: a navigation tile from 0.2.65
    (`repeat_pages`), any other entity but the bedside clock from 0.16.0 (`repeat_entities`, GitHub #83). Add then
    always puts a new tile on the screen. Remove and move name the copy they mean by a spot it covers or by its page:
    `slot` or `page` for remove, `from_slot` or `from_page` for a move (whose `slot` and `page` say where to), and each
    mention in an order takes the next copy. Without that they act on the first copy in spot order (app 0.2.78).

    On older firmware an add of an entity that is there changes that tile, and moves it when it names another place;
    a navigation tile it takes on several pages changes the copy on the named spot or page and gets a new copy
    anywhere else."""

    def __init__(self, layout, data, grid, repeat_pages, repeat_entities):
        self.tiles = [dict(tile) for tile in layout.get('tiles', [])]
        self.data, self.grid = data, grid
        self.repeat_pages, self.repeat_entities = repeat_pages, repeat_entities
        self.entity = str(data.get('entity') or '').strip()
        self.page = event_page(data, grid)
        self.slot = event_slot(data, self.page, grid)
        if self.slot is not None and self.page is None:
            self.page = grid.page_of(self.slot)

    @property
    def somewhere(self):
        """Whether the event names a place."""
        return self.page is not None or self.slot is not None

    def copies(self):
        if not self.entity:
            raise ValueError(t('addon.errors.events.name_the_entity'))
        return copies_of(self.tiles, self.entity)

    def the_copy(self, copies, page, slot):
        found = pick_copy(copies, page, slot, self.grid)
        if not found:
            raise ValueError(not_there(self.entity, page, slot))
        return found

    def remove(self):
        copies = self.copies()
        page, slot = event_source(self.data, self.grid)
        if page is None:
            page, slot = self.page, self.slot
        if not copies:
            raise ValueError(t('addon.errors.events.not_on_screen', entity=self.entity))
        found = self.the_copy(copies, page, slot)
        # The copy that was named itself, not the first tile equal to it.
        self.tiles = [tile for tile in self.tiles if tile is not found]
        return found

    def move(self):
        copies = self.copies()
        if not copies:
            raise ValueError(t('addon.errors.events.add_it_first', entity=self.entity))
        found = self.the_copy(copies, *event_source(self.data, self.grid))
        if not self.somewhere:
            raise ValueError(t('addon.errors.events.move_where'))
        found.pop('slot', None)
        place_tile(found, self.tiles, self.page, self.slot, self.grid)
        return found

    # ----- Add

    def add(self):
        copies = self.copies()
        if (not entity_id(self.entity) and self.entity not in BUILTIN) or page_target(self.entity) > self.grid.pages:
            raise ValueError(t('addon.errors.events.not_for_a_screen', entity=self.entity))
        found, named = self.changed_by_add(copies)
        if found is None:
            return self.add_new()
        size, slot = tile_size(found), found.get('slot')
        self.fill_in(found, tile_options(self.data, found.get('options'), found['entity']))
        if slot is None or (self.somewhere and not named):
            self.place_again(found, slot, named)
        elif tile_size(found) != size and not self.grows_in_place(found):
            self.place_again(found, slot, named)
        return found

    def changed_by_add(self, copies):
        """(the tile an add changes or None for a new one, whether the event named that copy by its place). Add is add
        (firmware 0.16.0+): a new tile, whatever is there already; the bedside clock alone stays one. Before that a
        navigation tile the firmware takes more than once changes the copy on the named spot or page, and anywhere
        else a new copy goes (app 0.2.78). Every other tile, or one without a place, is the one there."""
        if self.repeat_entities and self.entity not in KEY_HOLDERS:
            return None, False
        if copies and self.repeat_pages and page_target(self.entity) and self.somewhere:
            found = pick_copy(copies, self.page, self.slot, self.grid)
            return found, found is not None
        return (copies[0] if copies else None), False

    def add_new(self):
        options = tile_options(self.data, None)
        # A new clock starts with the fan, as in the editor (CLOCK_DEFAULT_DISPLAY); an older screen draws it as the dial.
        if self.entity == 'screen.clock':
            options.setdefault('display', CLOCK_DEFAULT_DISPLAY)
        tile = {'entity': self.entity, 'name': ''}
        self.fill_in(tile, options)
        if len(self.tiles) >= self.grid.max_tiles:
            raise ValueError(t('addon.errors.events.screen_full', n=self.grid.max_tiles))
        self.tiles.append(tile)
        place_tile(tile, self.tiles, self.page, self.slot, self.grid)
        return tile

    def fill_in(self, tile, options):
        if 'size' in options:
            options['size'] = event_size(options['size'], self.grid)
        if self.data.get('name') not in (None, ''):
            tile['name'] = str(self.data['name']).strip()
        if options:
            tile['options'] = options
        else:
            tile.pop('options', None)

    def grows_in_place(self, tile):
        """A tile that just grew keeps its spot when the cells it needs are free."""
        size, slot = tile_size(tile), tile['slot']
        if size == 'full' and slot != self.grid.page_start(slot):
            return False
        if size in ('wide', 'square') and not self.grid.wide_fits(slot):
            return False
        others = [other for other in self.tiles if other is not tile]
        return self.grid.fits(slot, size) and not set(self.grid.footprint(slot, size)) & occupied_cells(others, grid=self.grid)

    def place_again(self, tile, slot, named):
        """`slot`: where it stood. A tile that grew to the whole page stays on its page when that is otherwise empty."""
        tile.pop('slot', None)
        stays = named or not self.somewhere
        if stays and slot is not None and tile_size(tile) == 'full':
            try:
                place_tile(tile, self.tiles, self.grid.page_of(slot), grid=self.grid)
            except ValueError:
                place_tile(tile, self.tiles, grid=self.grid)
        elif named:
            place_tile(tile, self.tiles, self.grid.page_of(slot), grid=self.grid)
        else:
            place_tile(tile, self.tiles, self.page, self.slot, self.grid)

    # ----- Order

    def order(self):
        """The named tiles first, in the order they are named: on the screen, or on the page the event names."""
        picked = self.picked(self.wanted())
        taken = {id(tile) for tile in picked}
        rest = [tile for tile in self.tiles if id(tile) not in taken]
        if self.page is None:
            self.tiles = picked + rest
            for tile, cell in zip(self.tiles, packed_slots(self.tiles, self.grid)):
                tile['slot'] = cell
        else:
            pack_page(picked + [tile for tile in rest if page_of(tile, self.grid) == self.page], self.page, self.grid)

    def wanted(self):
        wanted = self.data.get('entities') or self.data.get('order') or []
        if isinstance(wanted, str):
            wanted = wanted.split(',')
        wanted = [name for name in (str(item).strip() for item in wanted) if name]
        if not wanted:
            raise ValueError(t('addon.errors.events.order_needed'))
        return wanted

    def picked(self, wanted):
        """A tile for each name, the next copy at each mention; ValueError with the names that have none."""
        picked, missing, elsewhere, extra = [], [], [], []
        for name in wanted:
            copies = copies_of(self.tiles, name)
            here = [tile for tile in copies if self.page is None or page_of(tile, self.grid) == self.page]
            free = [tile for tile in here if not any(tile is other for other in picked)]
            if free:
                picked.append(free[0])
            else:
                (missing if not copies else elsewhere if not here else extra).append(name)
        if missing:
            raise ValueError(t('addon.errors.events.order_not_on_screen', entities=', '.join(missing)))
        if elsewhere:
            raise ValueError(t('addon.errors.events.order_not_on_page', page=self.page + 1, entities=', '.join(elsewhere)))
        if extra:
            extra = ', '.join(dict.fromkeys(extra))
            raise ValueError(t('addon.errors.events.named_too_often', entities=extra) if self.page is None
                             else t('addon.errors.events.named_too_often_page', page=self.page + 1, entities=extra))
        return picked


def apply_tile_event(layout, action, data, repeat_pages=False, grid=DEFAULT_GRID, repeat_entities=False):
    """The layout after one tile event (run_tile_event without the tile it acted on)."""
    return run_tile_event(layout, action, data, repeat_pages, grid, repeat_entities)[0]
