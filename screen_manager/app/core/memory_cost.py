"""What a layout takes of a screen's memory, by the costs its board states (docs/TILE_MEMORY.md)."""
import catalogue
from core.plugin_tiles import PLUGIN_MEMORY, PLUGIN_PLACEHOLDER_BYTES
from core.tiles import plugin_tile
from core.top_bar import bar_entities


def tile_cost(tile, memory):
    """What one tile takes inside a screen's chip (firmware 0.34.0+, docs/TILE_MEMORY.md), by the tile catalogue's
    price for its type (catalogue `memory`), what its own choices add (a tap that runs its own action, a second line set to
    one of its values, a tap or a hold of another choice than its own), and on a board without PSRAM the tile itself and, where it keeps one, its block of extras, whose
    sizes the screen gave in its hello (page_delivery.memory_of). The screen counts the same way (tile_memory::cost), and
    so does the editor (web/src/model/memory.ts): tests/fixtures/memory-conformance.json holds the cases."""
    entity = str(tile.get('entity', ''))
    if plugin_tile(entity):
        # A plugin's tile costs what its manifest says (plugin_host::bytes on the screen), and keeps its options and
        # data as extras.
        cost = PLUGIN_MEMORY.get(entity, PLUGIN_PLACEHOLDER_BYTES)
        return cost + (0 if memory['psram'] else memory['tile'] + memory['extra'])
    entry = catalogue.CARD_MEMORY.get(entity) or catalogue.MEMORY.get(entity.split('.', 1)[0], catalogue.DEAREST)
    options = tile.get('options') or {}
    action = options.get('tap') == 'action'
    line = isinstance(options.get('sub'), str) and options['sub'].startswith('attr:')
    press = entity != 'screen.button' and bool(options.get('button'))
    cost = entry['bytes'] + sum(catalogue.CHOICE_MEMORY[key] for key, has in (('action', action), ('line', line), ('press', press)) if has)
    if not memory['psram']:
        cost += memory['tile'] + (memory['extra'] if entry['extras'] or action or line else 0)
    return cost


def page_cost(page, memory):
    """What one page of a pages-v2 document takes inside the screen's chip: the catalogue's price of a page (its title),
    of each item of its top bar that shows an entity (its text) and, on a screen that draws sections (memory `sections`,
    its hello), of each of its sections; and on a board without PSRAM the page's own record, whose size the screen gave
    (`page`). The screen counts its text and moment items, which are the entity items, and the sections it was given."""
    entities = sum(1 for item in page.get('topbar', {}).get('trailing', []) if isinstance(item, dict) and item.get('type') == 'entity')
    sections = len(page.get('sections') or []) if memory.get('sections') else 0
    return (catalogue.CHOICE_MEMORY['page'] + entities * catalogue.CHOICE_MEMORY['bar_text']
            + sections * catalogue.CHOICE_MEMORY['section'] + (0 if memory['psram'] else memory.get('page', 0)))


def layout_cost(tiles, memory, pages=()):
    """What `tiles` (a flat layout's, the keys of a bedside clock included) and the document's `pages` take together
    inside the screen's chip, with the tiles of the top bar on a screen that gets them (memory `bar_cards`, bar_entities)
    and a tile without a cell for each alarm it wakes for and has on neither (memory `alarms`, alarm_screens)."""
    bar = bar_entities(pages, tiles) if memory.get('bar_cards') else ()
    on = {tile.get('entity') for tile in tiles} | set(bar)
    alarms = [entity for entity in memory.get('alarms') or () if entity not in on] if memory.get('bar_cards') else ()
    return (sum(tile_cost(tile, memory) for tile in tiles) + sum(page_cost(page, memory) for page in pages)
            + sum(tile_cost({'entity': entity}, memory) for entity in (*bar, *alarms)))
