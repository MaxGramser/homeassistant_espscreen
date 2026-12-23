"""The oldest firmware a layout still works on."""
import catalogue
from core.grid import FIRST_MAX_TILES, FULL_PAGE_MIN_FIRMWARE, is_full, LEGACY_MAX_TILES, TWENTY_TILES_MIN_FIRMWARE
from core.tiles import (ENERGY_MIN_FIRMWARE, ENERGY_TILE, is_key, MAP_TILE, MAP_TILE_MIN_FIRMWARE, NIGHTSTAND,
                        NIGHTSTAND_MIN_FIRMWARE, page_target)
from core.versions import ENTITY_REPEAT_MIN_FIRMWARE, NO_TITLE_MIN_FIRMWARE, PAGE_TILE_REPEAT_MIN_FIRMWARE


def repeated_page_tiles(tiles):
    """True when a navigation tile to the same page is on the screen more than once (firmware 0.2.65+)."""
    pages = [tile['entity'] for tile in tiles if page_target(tile['entity'])]
    return len(pages) != len(set(pages))


def repeated_entities(tiles):
    """True when any other entity is on the screen more than once, as tiles or keys (firmware 0.16.0+)."""
    others = [tile['entity'] for tile in tiles if not page_target(tile['entity'])]
    return len(others) != len(set(others))


def min_firmware(layout):
    """Oldest firmware that still accepts this layout; None when any version works. Every feature the layout uses names
    the firmware it needs, and the layout needs the newest of them: a tilting blind (0.3.1) beside an alarm panel
    (0.3.3) needs 0.3.3, which returning the first match got wrong before firmware 0.5.0."""
    tiles = layout['tiles']
    options = [t.get('options', {}) for t in tiles]
    # What each tile's type and chosen options ask (the catalogue: a type's `firmware`, an option's screen requirement
    # without an `else`), and what the layout as a whole asks.
    gates = [(True, version) for tile in tiles for version, _ in catalogue.gates(tile)] + [
        (any(t['entity'] == NIGHTSTAND or is_key(t) for t in tiles), NIGHTSTAND_MIN_FIRMWARE),
        (repeated_page_tiles(tiles), PAGE_TILE_REPEAT_MIN_FIRMWARE),
        (repeated_entities(tiles), ENTITY_REPEAT_MIN_FIRMWARE),
        (layout.get('title') == '', NO_TITLE_MIN_FIRMWARE),
        (any(t['entity'] == MAP_TILE for t in tiles), MAP_TILE_MIN_FIRMWARE),
        (any(t['entity'] == ENERGY_TILE for t in tiles), ENERGY_MIN_FIRMWARE),
        (len(tiles) > LEGACY_MAX_TILES or any(is_full(t) or page_target(t['entity']) for t in tiles), FULL_PAGE_MIN_FIRMWARE),
        (any(t['entity'] == 'screen.settings' for t in tiles), (0, 2, 44)),
        (any(o.get('background') == 'none' for o in options), (0, 2, 16)),
        (len(tiles) > FIRST_MAX_TILES, TWENTY_TILES_MIN_FIRMWARE),
    ]
    needed = [version for used, version in gates if used]
    return max(needed) if needed else None
