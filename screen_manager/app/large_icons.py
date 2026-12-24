"""Which icons a screen shows large: what its next build gives the big icon font (docs/ICONS.md, "The large size").

A board with an RGB panel or an ESP32-P4 runs its firmware from PSRAM, and ESP-IDF copies all of its fixed data there, the
fonts too. So an icon nobody looks at costs the room of a picture, a camera or a sound for as long as the screen is on:
the whole set large took 379 KB of a 4-inch Guition's 8 MB (GitHub #615). The big font therefore always holds what the
firmware draws large by itself (tile_icons.BIG_GLYPHS) and, beyond that, only what stands on this screen's own pages.

What is asked for here is read from the saved layout alone. Who writes it into a build is screen_icons.py; where the big
font lacks an icon the screen draws it in the usual size, so a list that is behind is never an empty spot.
"""
import button
import media_library
import tile_icons
from core.grid import tile_size

# A screen's pages may hold 128 tiles, a battery alone has a dozen icons. What someone set to large comes first.
MOST = 96
# The card a tap or a hold opens draws the entity's icon large whatever the tile's size: on its round key (hero_key_face:
# a lock, what is run) or in the place of a player's cover (media_placeholder_paint).
CARD = frozenset(('lock', 'script', 'scene', 'button', 'input_button', 'automation', 'media_player'))
# What such a card shows large beside that icon: a lock in each of its states, the key that stops a script, the items of a
# player's library without a picture.
ON_CARD = {'lock': ('lock', 'lock-open-variant', 'lock-clock', 'lock-alert'), 'script': ('stop',)}
# The keys on a tile, which grow with it (key_icon_face): those of the types that have them.
STEPS, MODES = ('minus', 'plus'), ('fire', 'snowflake', 'sun-snowflake-variant', 'thermostat-auto', 'water-percent', 'fan',
                                   'power', 'dots-horizontal')
KEYS = {'media_player': ('play', 'pause', 'stop', 'skip-previous', 'skip-next', 'volume-high', 'volume-off'),
        'cover': ('arrow-up', 'arrow-down', 'stop', 'arrow-expand-horizontal', 'arrow-collapse-horizontal',
                  'arrow-left', 'arrow-right', 'arrow-top-right', 'arrow-bottom-left'),
        'climate': STEPS + MODES, 'humidifier': STEPS + MODES, 'water_heater': STEPS + MODES,
        'number': STEPS, 'input_number': STEPS, 'select': ('chevron-left', 'chevron-right'),
        'input_select': ('chevron-left', 'chevron-right'), 'timer': ('play', 'pause', 'close'),
        'vacuum': ('play', 'pause', 'stop', 'home-map-marker')}


def chosen(tile):
    """The icon a person picked for this tile, by name; None for the automatic one."""
    name = (tile.get('options') or {}).get('icon')
    return name if name and name != 'auto' and tile_icons.known(name) else None


def asked(tiles):
    """The icons of the buttons set to a large icon: what a person expects to see large."""
    found = (chosen(tile) for tile in tiles if tile.get('entity') == button.ENTITY
             and ((tile.get('options') or {}).get('button') or {}).get('icon_size') == button.LARGE_ICON)
    return list(dict.fromkeys(name for name in found if name))


def of_tile(tile, state, entry):
    """Every icon this tile may show large, in any state of its entity."""
    entity = tile.get('entity') or ''
    domain, own = entity.split('.', 1)[0], chosen(tile)
    if entity == button.ENTITY:
        return [own] if own else []      # also at the usual size: Large then shows at once
    options = tile.get('options') or {}
    grown = tile_size(tile) != 'single' or options.get('display') == 'meter'
    names = [*(entity_icons(entity, own, state, entry) if grown or domain in CARD else ()), *ON_CARD.get(domain, ())]
    if domain == 'media_player':
        names += library_icons()
    return names + list(KEYS.get(domain, ())) if grown else names


def entity_icons(entity, own, state, entry):
    """The icon the screen shows for this entity (core.tile_icon), in every state it may have."""
    if own:
        return [own]
    attributes = (state or {}).get('attributes') or {}
    given = attributes.get('icon')
    if isinstance(given, str) and given.startswith('mdi:') and tile_icons.known(given[4:]):
        return [given[4:]]
    return tile_icons.ha_default_icons(entity, attributes, entry)


def library_icons():
    """What a player's library shows for an item without a picture, and a favourite for what it plays."""
    names = {code: name for name, code in tile_icons.GLYPHS.items()}
    return [names[code] for code in dict.fromkeys(media_library.CLASS_ICONS.values()) if code in names]


def wanted(tiles, states, registry):
    """The icons to add to the big font for these tiles, what a person asked for first, without those it always has."""
    names = asked(tiles)
    for tile in tiles:
        names += of_tile(tile, states.get(tile.get('entity')), registry.get(tile.get('entity')))
    return beyond_font(names)[:MOST]


def beyond_font(names):
    return list(dict.fromkeys(name for name in names if name not in tile_icons.BIG_GLYPHS and tile_icons.known(name)))
