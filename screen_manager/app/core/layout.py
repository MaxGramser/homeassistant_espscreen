"""A screen's layout, checked: its title, every tile, where each stands, and the pages (docs/PAGES.md). What a tile's
options may be is option_rules.py's. tests/test_page_layout.py"""
import button as button_tile
from core.grid import (DEFAULT_GRID, FIRMWARE_MAX_PAGES, FIRMWARE_MAX_TILES, packed_slots, span_of, span_offered,
                       tile_size)
from core.option_rules import plugin_tile_options, TileOptions
from core.settings import validate_settings
from core.tiles import (entity_id, is_key, KEY_DOMAINS, KEY_HOLDERS, NIGHTSTAND, page_target, placed, plugin_tile)
from core.top_bar import validate_header
from i18n import t

__all__ = ('validate_layout',)


def validate_layout(data, stored=False, grid=DEFAULT_GRID):
    """A layout as the editor, a tile event or the storage gives it. `stored`: loaded from the app's own data, where a
    tile setting this version doesn't know (saved by a newer app) stays as it is instead of stopping the app.

    `grid` is the screen's (grid_of): every position is checked against its cells, as a save or an event does. `None`
    is for when no screen is in hand (the store at start-up, a setting kept beside the tiles of an offline screen):
    the positions are then only kept within what any screen holds, because which grid they were made on is only
    known once the screen is."""
    if not isinstance(data, dict):
        raise ValueError(t('addon.errors.layout.invalid'))
    title, tiles = data.get('title'), data.get('tiles')
    most = grid.max_tiles if grid else FIRMWARE_MAX_TILES
    # An empty title is a screen without one (firmware 0.17.0+, min_firmware): its top bar shows the home key alone.
    if not isinstance(title, str) or len(title.encode()) > 96:
        raise ValueError(t('addon.errors.layout.title'))
    if not isinstance(tiles, list) or len(tiles) > most:
        raise ValueError(t('addon.errors.layout.tiles_max', n=most))
    clean, seen = [], set()
    for tile in tiles:
        check_entity(tile, seen, grid)
        clean.append(checked_tile(tile, stored, grid))
        seen.add(tile['entity'])
    result = {'title': title.strip(), 'tiles': in_place(clean, [tile.get('slot') for tile in placed(tiles)], grid)}
    pages = grid.pages if grid else FIRMWARE_MAX_PAGES
    # Pages kept on purpose, empty ones included; the screen shows at least what the tiles need.
    if 'pages' in data:
        if type(data['pages']) is not int or not 1 <= data['pages'] <= pages:
            raise ValueError(t('addon.errors.layout.pages', n=pages))
        result['pages'] = data['pages']
    if titles := page_titles(data.get('page_titles', []), pages):
        result['page_titles'] = titles
    if 'settings' in data:
        result['settings'] = validate_settings(data['settings'])
    if 'header' in data:
        result['header'] = validate_header(data['header'])
    return result


def check_entity(tile, seen, grid):
    """ValueError for a tile of something no screen shows, or that may stand on it once and is there already."""
    if not isinstance(tile, dict) or not (entity_id(tile.get('entity')) or plugin_tile(tile.get('entity'))):
        raise ValueError(t('addon.errors.layout.unsupported'))
    # A navigation tile goes to a page the screen has: eight, or what its board takes (firmware 0.34.0+).
    if page_target(tile['entity']) > (grid.pages if grid else FIRMWARE_MAX_PAGES):
        raise ValueError(t('addon.errors.layout.unsupported'))
    # Any entity may stand on several tiles (min_firmware asks 0.2.65 for a navigation tile, 0.16.0 for the rest);
    # the bedside clock appears once, as its keys name it.
    if tile['entity'] in seen and tile['entity'] in KEY_HOLDERS:
        raise ValueError(t('addon.errors.layout.once'))


def checked_tile(tile, stored, grid):
    """One tile as it is kept: its entity, name and options, and for a key which clock it stands under."""
    name = tile.get('name', '')
    if not isinstance(name, str) or len(name.encode()) > 80:
        raise ValueError(t('addon.errors.layout.tile_name'))
    item = {'entity': tile['entity'], 'name': name.strip()}
    if is_key(tile):
        if not isinstance(tile['in'], str) or type(tile.get('key')) is not int or 'slot' in tile or \
                tile['entity'].split('.')[0] not in KEY_DOMAINS:
            raise ValueError(t('addon.errors.layout.unsupported'))
        item.update({'in': tile['in'], 'key': tile['key']})
    if stored and 'options' in tile and not understood(tile):
        # The screen ignores what its firmware doesn't know either.
        item['options'] = dict(tile['options']) if isinstance(tile['options'], dict) else {}
    elif plugin_tile(tile['entity']):
        if options := plugin_tile_options(tile.get('options', {}), grid.pages if grid else FIRMWARE_MAX_PAGES):
            item['options'] = options
    # The bedside clock is the whole page also when it comes without options (GitHub #475), and a button without them
    # is refused for what it lacks: one rule for every way in.
    elif 'options' in tile or tile['entity'] in (NIGHTSTAND, button_tile.ENTITY):
        item['options'] = TileOptions(tile, stored, grid).checked()
    return item


def understood(tile):
    """Whether this version takes the options of a tile from the store."""
    try:
        validate_layout({'title': 'stored', 'tiles': [{'entity': tile['entity'], 'options': tile['options']}]})
    except ValueError:
        return False
    return True


def in_place(clean, given, grid):
    """The tiles in the order of their place, then the keys in their holder's order and their own. `given`: the places the
    placed tiles came with, every one or none (an older editor sends none and keeps its order)."""
    keys, tiles = [item for item in clean if is_key(item)], placed(clean)
    check_keys(keys, {item['entity'] for item in tiles if item['entity'] in KEY_HOLDERS})
    if any(slot is not None for slot in given):
        occupied = set()
        for item, slot in zip(tiles, given):
            stand(item, slot, grid, occupied)
        tiles.sort(key=lambda item: item['slot'])
    else:
        for item, slot in zip(tiles, packed_slots(tiles, grid or DEFAULT_GRID)):
            item['slot'] = slot
    order = {item['entity']: n for n, item in enumerate(tiles)}
    return tiles + sorted(keys, key=lambda item: (order[item['in']], item['key']))


def check_keys(keys, holders):
    """The keys stand under a tile that holds keys (KEY_HOLDERS), each on a place of its own there."""
    places = set()
    for item in keys:
        if item['in'] not in holders or not 0 <= item['key'] < KEY_HOLDERS[item['in']] or (item['in'], item['key']) in places:
            raise ValueError(t('addon.errors.layout.position'))
        places.add((item['in'], item['key']))


def stand(item, slot, grid, occupied):
    """Put a tile on a cell, where this grid has room for its size and no other tile stands."""
    if type(slot) is not int or not 0 <= slot < (grid.max_slots if grid else FIRMWARE_MAX_TILES):
        raise ValueError(t('addon.errors.layout.position'))
    item['slot'] = slot
    if grid is None:
        return
    size = tile_size(item)
    if size == 'full' and slot % grid.slots:
        raise ValueError(t('addon.errors.layout.full_page_top'))
    if size == 'wide' and not grid.wide_fits(slot):
        raise ValueError(t('addon.errors.layout.wide_left'))
    # A span must be one this grid takes: a rectangle the names already say, or the whole page, is refused.
    if (span_of(size) and not span_offered(*span_of(size), grid)) or not grid.fits(slot, size):
        raise ValueError(t('addon.errors.layout.position'))
    cells = set(grid.footprint(slot, size))
    if cells & occupied:
        raise ValueError(t('addon.errors.layout.same_spot'))
    occupied |= cells


def page_titles(names, pages):
    """A title of its own for a page (app 0.2.105). The screen's title stands on every page, which is what most screens
    want; a page that should say something else says it here, and an empty entry means the screen's. Trailing empty
    entries are dropped, so a layout where nobody set one carries nothing at all. Page 1 carries its own like any other
    page (app 0.2.123): the firmware falls back to the screen's title per page (runtime_model.h, title_of), and a
    title that belongs to its page survives a reorder of the row."""
    if not isinstance(names, list) or len(names) > pages:
        raise ValueError(t('addon.errors.layout.page_titles', n=pages))
    if any(not isinstance(name, str) or len(name.encode()) > 96 for name in names):
        raise ValueError(t('addon.errors.layout.page_title'))
    titles = [name.strip() for name in names]
    while titles and not titles[-1]:
        titles.pop()
    return titles
