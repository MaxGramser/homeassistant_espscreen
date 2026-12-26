"""A screen's layout as Home Assistant reads it: which tile is where, for an assistant or an automation."""
import json

import button as button_tile
from core.screens import grid_of
from core.tiles import is_key, page_target, placed


def layout_snapshot(screen, layout, grid=None, pages=None):
    """What a screen shows, for the sensor the app publishes in Home Assistant: the grid of its pages and one entry
    per tile with the page and the spot it is in, so an assistant can read the screen before it changes it. The
    column is `left` or `right` on a two-column screen and the column's number, counted from 1, on any other.
    `pages` are the screen's pages in order, (id, title) each: they are published as `page_list`, so an automation can
    name a page by the id that stays with it instead of by its number, which is only its place."""
    grid = grid or grid_of(screen)
    tiles = []
    holders = {tile['entity']: tile.get('slot', 0) for tile in placed(layout.get('tiles', []))}
    for tile in sorted(placed(layout.get('tiles', [])), key=lambda item: item.get('slot', 0)) + [t for t in layout.get('tiles', []) if is_key(t)]:
        slot, options = holders.get(tile['in'], 0) if is_key(tile) else tile.get('slot', 0), tile.get('options', {})
        if is_key(tile):
            # A key has no spot of its own: it names the tile it stands under and its place there, counted from 1.
            tiles.append({'entity': tile['entity'], 'name': tile.get('name') or '', 'page': grid.page_of(slot) + 1,
                          'under': tile['in'], 'key': tile['key'] + 1, 'tap': options.get('tap', 'auto')})
            continue
        tiles.append({'entity': tile['entity'], 'name': tile.get('name') or '',
                      'page': grid.page_of(slot) + 1, 'row': grid.row_of(slot), 'column': grid.column_word(slot), 'slot': slot,
                      'size': options.get('size', 'single'), 'controls': options.get('controls', ''),
                      'display': options.get('display', 'standard'), 'tap': options.get('tap', 'auto'),
                      **({'action': options['action']} if options.get('tap') == 'action' and 'action' in options else {}),
                      **({'to_page': page_target(tile['entity'])} if page_target(tile['entity']) else {}),
                      # What a button does, or a tile whose tap or hold someone chose, with its pages by number, and a
                      # button's own second line (docs/BUTTON.md).
                      **({'button': options['button']} if options.get('button') else {}),
                      **({'line': options['sub'][5:]} if tile['entity'] == button_tile.ENTITY and str(options.get('sub') or '').startswith('text:') else {})})
    snapshot = {'screen': screen.get('name', ''), 'node': screen.get('node') or '', 'title': layout.get('title', ''),
                'columns': grid.columns, 'rows': grid.rows, 'max_pages': grid.pages, 'max_tiles': grid.max_tiles,
                'pages': max([tile['page'] for tile in tiles], default=1), 'tiles': tiles}
    if pages:
        snapshot['page_list'] = [{'number': number, 'id': page_id, 'title': title} for number, (page_id, title) in enumerate(pages, 1)]
    # A screen of more than 64 tiles (firmware 0.34.0+) can pass the 16 KB Home Assistant's recorder keeps of a state's
    # attributes: then a tile leaves out what it has by default (single, no controls, the standard display, the automatic
    # tap), which a reader takes as said. A layout that fits keeps every field, as it always did.
    if len(json.dumps(snapshot, ensure_ascii=False, separators=(',', ':')).encode()) > SNAPSHOT_MOST:
        for tile in tiles:
            for key, default in SNAPSHOT_DEFAULTS.items():
                if tile.get(key) == default: tile.pop(key)
    return snapshot


# The most a layout sensor's attributes take before its tiles leave out their defaults: under the 16384 bytes Home
# Assistant's recorder keeps, with room for the friendly name and the icon publish_layouts adds.
SNAPSHOT_MOST = 15 * 1024
SNAPSHOT_DEFAULTS = {'size': 'single', 'controls': '', 'display': 'standard', 'tap': 'auto'}
