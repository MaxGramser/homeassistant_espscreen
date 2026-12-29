"""A page as the tools show it and take it (docs/MCP.md, "The form of a page"), to and from the page document
(page_layout.py). Reading and writing have one form: what read_screen shows can be written back as it is.

A tile: {id, entity, name, size, row, column, and its options}. Rows and columns count from 1, as people do. The entity is
one of Home Assistant's, one of the screen's own (screen.clock ...), `page:<page>` for a tile that goes to a page, or
`plugin:<plugin>.<tile>`."""
from copy import deepcopy

import core
from mcp_server import options as words
from mcp_server.presses import opens, tile_does
from mcp_server.seats import WORD
from mcp_server.tool import Refused, unknown
from page_layout import attach_keys, compile_tiles, new_id, placed_tiles, section_of, sections_of, tile_from_fields

PAGE = 'page:'
PLACE = ('row', 'column')
# What reading adds for the reader; writing it back changes nothing.
SAID = ('does', 'goes_to', 'shown_as', 'section')
OWN = ('id', 'entity', 'name', *PLACE, 'keys')
KEY_FIELDS = ('entity', 'name', 'icon', 'overlay', 'tap', 'action', 'guard')
TITLE_BYTES = 96


# ----- Out of the document

def titles(layout):
    """{page id: its title, else its number}."""
    return {page['id']: title_of(page) or str(n + 1) for n, page in enumerate(layout['pages'])}


def title_of(page):
    title = page['topbar']['title']
    return title['text'] if title['source'] == 'text' else ''


def tiles_out(layout, grid, ha):
    """[(page id, [tile ...])] in reading order, each as the tools show it."""
    compiled = compile_tiles(layout, grid)
    keys = [tile for tile in compiled if 'slot' not in tile]
    pages, at, out = titles(layout), 0, []
    for page in layout['pages']:
        shown = []
        for tile, row, column in placed_tiles(page):
            shown.append(tile_out(page, tile, compiled[at], pages, keys, ha))
            at += 1
        out.append((page['id'], shown))
    return out


def tile_out(page, tile, flat, pages, keys, ha):
    entity, content = flat['entity'], tile['content']
    options = {key: deepcopy(value) for key, value in (flat.get('options') or {}).items()}
    if entity == 'screen.clock':
        options.setdefault('display', core.DISPLAYS['screen'][0])   # said, for a new clock starts with another face (tile_in)
    place = tile['placement']
    out = {'id': tile['id'], 'entity': entity, 'size': options.pop('size', 'single'), 'row': place['row'] + 1, 'column': place['column'] + 1}
    if content['kind'] == 'navigation':
        target = content['target']
        out['entity'] = PAGE + (target.get('pageId') or 'home')
        out['goes_to'] = pages.get(target.get('pageId'), 'the home page')
    if flat['name']:
        out['name'] = flat['name']
    elif content['kind'] == 'entity':
        out['shown_as'] = friendly(ha, entity)
    if 'button' in tile['interaction']:
        options['button'] = deepcopy(tile['interaction']['button'])   # its pages by their ids, which stay with them
        if 'ask' not in options['button'] and opens(tile, entity, ha.states):
            options['button']['ask'] = False   # said, for a new one asks first (Draft.ask_first)
    if 'presets' in options:
        options['presets'] = words.preset_out(options['presets'])
    out |= options
    mine = [key for key in keys if key['in'] == entity]
    if mine:
        out['keys'] = [{'entity': key['entity'], **({'name': key['name']} if key['name'] else {}), **(key.get('options') or {})}
                       for key in sorted(mine, key=lambda key: key['key'])]
    section = section_of(page, tile)
    if section:
        out['section'] = section_word(section)
    if does := tile_does(tile, entity, pages, ha.states):
        out['does'] = does
    return out


def friendly(ha, entity):
    """Home Assistant's name of an entity, or its id."""
    name = ((ha.states.get(entity) or {}).get('attributes') or {}).get('friendly_name')
    return name if isinstance(name, str) and name else entity


def section_word(section):
    """What a section is called: its title, or the word for the console or the sidebar."""
    return WORD[section['place']] if 'place' in section else section['title']


def section_out(section):
    place = section['placement']
    out = {'id': section['id'], **({'place': WORD[section['place']]} if 'place' in section else {'title': section['title']})}
    out |= {key: section[key] for key in ('icon', 'summary', 'contrast', 'light') if key in section}
    if 'contrastTiles' in section:
        out['contrast_tiles'] = section['contrastTiles']
    return {**out, 'row': place['row'] + 1, 'column': place['column'] + 1, 'columns': place['columns'], 'rows': place['rows']}


def bar_out(page):
    return [{key: deepcopy(value) for key, value in item.items() if key != 'id'} for item in page['topbar']['trailing']]


def page_out(layout, page, tiles):
    """A page as the tools show it. `tiles`: its tiles, from tiles_out."""
    out = {'id': page['id'], 'number': layout['pages'].index(page) + 1, 'title': title_of(page)}
    if layout['homePageId'] == page['id']:
        out['home'] = True
    if 'icon' in page:
        out['icon'] = page['icon']
    if page['navigation']['excludeFromPagination']:
        out['in_swipe'] = False
    if not page['navigation'].get('showInDock', True):
        out['in_dock'] = False
    if not page['topbar']['leading']:
        out['home_key'] = False
    return {**out, 'top_bar': bar_out(page), 'sections': [section_out(section) for section in sections_of(page)], 'tiles': tiles}


def drawing(page, grid):
    """The page as text, a letter per tile: rows of cells, `.` for a free one, `-` for what is left of a console or a sidebar, and which
    letter is which tile."""
    letters = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+*'
    lines = [['.'] * grid.columns for _ in range(grid.rows)]
    for section in sections_of(page):
        if 'place' in section:
            block = section['placement']
            for r in range(block['row'], block['row'] + block['rows']):
                lines[r][block['column']:block['column'] + block['columns']] = ['-'] * block['columns']
    named = {}
    for n, (tile, row, column) in enumerate(placed_tiles(page)):
        letter = letters[n % len(letters)]
        named[letter] = tile['id']
        for r in range(row, row + tile['placement']['rows']):
            for c in range(column, column + tile['placement']['columns']):
                lines[r][c] = letter
    return {'rows': [' '.join(line) for line in lines], 'tiles': named}


# ----- Into the document

def options_in(data, current, entity, grid, known=False):
    """The options of a tile, as the app keeps them, from what a tool was given on top of what the tile has. None takes one
    away. The size as the grid has it. `known`: the tile was on the screen before."""
    for key in data:
        if key not in words.known() and key not in OWN and key not in SAID:
            raise unknown('option of a tile', key, {*words.known(), *OWN})
    asked = {key: value for key, value in data.items() if key in core.TILE_EVENT_OPTIONS or key in ('action', 'data')}
    if isinstance(asked.get('action'), dict):
        asked['data'] = asked['action'].get('data')
        asked['action'] = asked['action'].get('action')
    if 'presets' in asked:
        asked['presets'] = words.preset_in(asked['presets'])
    options = core.tile_options(asked, current, entity)
    for key in words.MORE:
        if data.get(key) is not None:
            options[key] = deepcopy(data[key])
    for key, value in data.items():
        if value is None:
            options.pop(words.ALSO.get(key, key), None)
    if data.get('action', '') is None and options.get('tap') == 'action':
        options.pop('tap')
    size = core.event_size(options.pop('size', 'single'), grid)
    if known and data.get('size') is not None and options.get('display') not in core.WIDE_ONLY:
        # An event's tile with a slider and no size is a wide one; here a size was said, and the editor keeps the slider of a
        # tile that was made one cell for when it grows again.
        size = core.event_size(data['size'], grid)
    return {**options, **({'size': size} if size != 'single' else {})}


def named(data, current=''):
    name = data.get('name', current)
    return '' if name is None else str(name).strip()


def tile_in(data, grid, pages, tile_id=None, old=None):
    """(the document's tile, its keys, what was asked and means nothing on it) for what a tool was given. `pages`: the
    draft's way to find a page. `old`: (name, options) of the tile it changes. The tile stands at the first cell: where it
    goes is the draft's."""
    given = str(data.get('entity') or '').strip()
    entity, target = given, None
    if given.lower().startswith(PAGE):
        target = pages.target(given[len(PAGE):])
        entity = f'screen.page_{pages.number(target)}'
    elif core.page_target(given):
        target = pages.target(str(core.page_target(given)))
    name, current = old or ('', None)
    asked = options_in(data, current, entity, grid, bool(tile_id or old))
    if entity == 'screen.clock' and old is None:
        asked.setdefault('display', core.CLOCK_DEFAULT_DISPLAY)
    if isinstance(asked.get('button'), dict):
        asked['button'] = pages.numbered(asked['button'])
    try:
        checked = core.validate_layout({'title': '', 'tiles': [{'entity': entity, 'name': named(data, name), 'slot': 0,
                                                                **({'options': asked} if asked else {})}]}, grid=grid)['tiles'][0]
    except ValueError as error:
        raise Refused(f'Tile {given or "without an entity"}: {error}{hint(entity, asked, error)}') from None
    tile = tile_from_fields(checked, grid, pages.ids(), (lambda: tile_id) if tile_id else new_id)
    if target == 'home':
        tile['content'] = {'kind': 'navigation', 'target': {'kind': 'home'}}
    kept = checked.get('options') or {}
    lost = sorted(key for key in data if data[key] is not None and key in words.known() and key not in ('size', 'data')
                  and words.ALSO.get(key, key) not in kept and not default(words.ALSO.get(key, key), data[key]))
    return tile, keys_in(data.get('keys'), entity), lost


def default(option, value):
    """Whether a value is what a tile does without the option, so leaving it out loses nothing."""
    if value is True:
        return option in ('takeover', *words.ON)
    first = {**core.PICTURE_OPTIONS, **core.MAP_OPTIONS, **core.COVER_DRAWN}.get(option, (None,))[0]
    return value in ('auto', 'none', 'on', 'standard', False, [], {}, first, words.STARTS.get(option))


def hint(entity, asked, error):
    """The values an option takes, when the app refused one."""
    domain = entity.split('.')[0]
    values = {**words.fixed(domain), 'display': list(core.DISPLAYS.get(domain, ('standard', 'watch'))),
              'controls': ['none', *(key for key, _ in core.CONTROLS.get(domain, ()))]}
    option = getattr(error.args[0], 'params', {}).get('setting') if error.args else None
    if option is None:
        option = {'addon.errors.layout.no_direct_control': 'controls', 'addon.errors.layout.background': 'background'}.get(
            getattr(error.args[0], 'key', None) if error.args else None)
    if option not in asked or option not in values:
        return ''
    return f' {option} takes {", ".join(str(value) for value in values[option])}.'


def keys_in(keys, entity):
    """A bedside clock's keys as the flat tiles they are, or None when nothing was said of them."""
    if keys is None:
        return None
    if entity not in core.KEY_HOLDERS:
        raise Refused(f'Only {", ".join(core.KEY_HOLDERS)} has keys.')
    out = []
    for n, key in enumerate(keys if isinstance(keys, list) else [keys]):
        key = {'entity': key} if isinstance(key, str) else key
        if not isinstance(key, dict) or set(key) - {*KEY_FIELDS, *SAID}:
            raise Refused(f'A key takes {", ".join(KEY_FIELDS)}.')
        options = {name: key[name] for name in KEY_FIELDS[2:] if key.get(name) is not None}
        if 'action' in options:
            options.setdefault('tap', 'action')
        out.append({'entity': str(key.get('entity') or ''), 'name': named(key), 'in': entity, 'key': n, **({'options': options} if options else {})})
    return out


def with_keys(tile, keys, entity):
    """The keys under their clock, each with the id it had."""
    if keys is None:
        return
    layout = {'homePageId': '0', 'pages': [{'id': '0', 'tiles': [tile]}]}
    attach_keys(layout, keys, previous=tile.get('children'))


def bar_in(items, before=()):
    """A top bar as the document keeps it: an item is an object, a word such as "clock", or an entity's id. One that was
    there `before` keeps its id."""
    out, ids = [], [({key: value for key, value in item.items() if key != 'id'}, item['id']) for item in before]
    for item in items:
        if isinstance(item, str):
            item = {'type': 'entity', 'entity': item} if '.' in item else {'type': item}
        if not isinstance(item, dict):
            raise Refused('A top bar item is an object, a word such as "clock", or an entity.')
        # With the defaults the app writes out, so the same item reads the same.
        clean = core.validate_header({'items': [{key: value for key, value in item.items() if key != 'id' and value is not None}]})['items'][0]
        known = next((one for one in ids if one[0] == clean), None)
        if known:
            ids.remove(known)
        out.append({**clean, 'id': known[1] if known else new_id()})
    return out


def title_in(text):
    text = str(text or '').strip()
    if len(text.encode()) > TITLE_BYTES:
        raise Refused(f'A page title holds {TITLE_BYTES} bytes at most.')
    return {'source': 'text', 'text': text} if text else {'source': 'screen'}
