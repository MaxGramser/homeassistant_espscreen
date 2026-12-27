"""The top bar of a page: the screen's name on the left, up to six items on the right."""
import json
import re

import catalogue
import tile_icons
from i18n import t
from core.grid import FIRMWARE_MAX_BAR_ITEMS
from core.tiles import CAMERA_DOMAINS, DOMAINS, plugin_tile


# ----- Top bar (firmware 0.2.32+): the screen name on the left, up to six items on the right.
# Without a `header` the screen keeps its name and the clock of `show_clock`. -----
HEADER_MIN_FIRMWARE = (0, 2, 32)

# Firmware 0.2.33+ takes a whole message in one API action (esphome.<node>_screen_message)
# and answers a keepalive ping with its layout revision; older firmware gets base64
# chunks in the text inbox and a full repeat every keepalive.
TRANSPORT_MIN_FIRMWARE = (0, 2, 33)
MESSAGE_ACTION = 'screen_message'
HEADER_MAX_ITEMS = FIRMWARE_MAX_BAR_ITEMS

# Items the screen draws on its own clock, without Home Assistant; their labels are in the translations (header_bar.catalogue,
# app 0.2.90).
HEADER_BUILTIN = ('clock', 'analog', 'date')

# The screen's own items (firmware 0.38.0, GitHub #130): its Wi-Fi signal, and a mark while Home Assistant or Tessera is
# away. The screen reads both itself, so they stay when Home Assistant goes; a screen gets them once its hello names
# BAR_STATUS_FEATURE, and an older one simply goes without (header_bar.message).
HEADER_STATUS = ('wifi', 'link', 'battery')
BAR_STATUS_FEATURE = 'bar_status'
BAR_STATUS_MIN_FIRMWARE = (0, 38, 0)

# What the Wi-Fi item shows beside its bars, and when it shows.
WIFI_CONTENTS = ('icon', 'percent', 'dbm')
WIFI_SHOWS = ('always', 'weak')

# The battery item (firmware 0.41.0, docs/BATTERY.md): only a screen with a battery has it, which it says in its hello
# (BATTERY_FEATURE) and which its board says before it ever connected (boards.json `battery`). It shows Home Assistant's
# battery icon alone or with the percentage, always or only while the battery runs low.
BATTERY_FEATURE = 'battery'
BATTERY_MIN_FIRMWARE = (0, 41, 0)
BATTERY_CONTENTS = ('icon', 'percent')
BATTERY_SHOWS = ('always', 'low')

# Cards from the top bar (firmware 0.56.0): an entity's item opens the card holding its tile opens (runtime_tiles::hold_card).
# A screen whose hello names BAR_CARDS_FEATURE gets, after its other tiles, a tile without a cell for every entity in a
# top bar that is on no tile (bar_entities), and each entity's item names the tile whose card it opens (`d`, bar_cards).
BAR_CARDS_FEATURE = 'bar_cards'


def bar_entities(pages, tiles):
    """The entities in the pages' top bars that are on none of `tiles`, once each and in the order the bars name them: the
    tiles of the top bar a screen gets (BAR_CARDS_FEATURE). Only a type the screen draws a card for (a file in catalogue/).
    The editor counts the same ones (web/src/model/memory.ts barEntities)."""
    on_tiles, out = {str(tile.get('entity', '')) for tile in tiles}, []
    for page in pages:
        for item in (page.get('topbar') or {}).get('trailing') or []:
            entity = item.get('entity') if isinstance(item, dict) and item.get('type') == 'entity' else None
            if (isinstance(entity, str) and entity not in on_tiles and entity not in out and not entity.startswith('screen.')
                    and entity.split('.', 1)[0] in catalogue.DOMAINS):
                out.append(entity)
    return out


def bar_cards(tiles):
    """Which tile's card each entity's item in the top bar opens (`d`, BAR_CARDS_FEATURE): its first tile, one on a page,
    a key of a bedside clock or a tile of the top bar."""
    cards = {}
    for index, tile in enumerate(tiles):
        cards.setdefault(tile['entity'], index)
    return cards


# A plugin's item (plugin API 0.8): its icon and the words its plugin gives, or its icon alone, as a person chooses.
PLUGIN_ITEM_CONTENTS = ('all', 'icon')

# Only shown, never controlled: the top bar takes these besides every tile domain. A type that becomes a tile (a file
# under catalogue/) leaves this list: tests/test_catalogue.py holds the two apart.
HEADER_ONLY_DOMAINS = frozenset('device_tracker zone counter event input_datetime'.split())

# What an entity item shows: its status, when it last changed, or its icon alone (GitHub #144, any firmware with a top bar:
# the screen draws an item without text as its icon).
HEADER_CONTENTS = ('state', 'last_changed', 'icon')
HEADER_SHOWS = ('always', 'active')


def header_entity(value):
    return (isinstance(value, str) and len(value) <= 120 and re.fullmatch(r'[a-z0-9_]+\.[a-z0-9_]+', value) is not None
            and value.split('.')[0] in (DOMAINS - {'screen'} - CAMERA_DOMAINS) | HEADER_ONLY_DOMAINS)


def header_items(layout):
    """Items the top bar shows: the stored ones, else what firmware before the top bar drew (the clock)."""
    if 'header' in layout:
        return layout['header']['items']
    return [{'type': 'clock'}] if layout.get('settings', {}).get('show_clock', True) else []


def validate_header(data, most=HEADER_MAX_ITEMS):
    """A top bar: at most `most` items, six unless the screen takes more (Grid.bar_items, firmware 0.34.0+)."""
    if not isinstance(data, dict) or set(data) - {'items'} or not isinstance(data.get('items'), list):
        raise ValueError(t('addon.errors.top_bar.invalid'))
    if len(data['items']) > most:
        raise ValueError(t('addon.errors.top_bar.full', n=most))
    items, seen = [], set()
    for item in data['items']:
        kind = item.get('type') if isinstance(item, dict) else None
        if kind in HEADER_BUILTIN or kind == 'link':
            if set(item) != {'type'}:
                raise ValueError(t('addon.errors.top_bar.invalid_setting'))
            clean = {'type': kind}
        elif kind in ('wifi', 'battery'):
            if set(item) - {'type', 'content', 'show'}:
                raise ValueError(t('addon.errors.top_bar.unknown_setting'))
            clean = {'type': kind, 'content': item.get('content', 'icon'), 'show': item.get('show', 'always')}
            contents, shows = (WIFI_CONTENTS, WIFI_SHOWS) if kind == 'wifi' else (BATTERY_CONTENTS, BATTERY_SHOWS)
            if clean['content'] not in contents or clean['show'] not in shows:
                raise ValueError(t('addon.errors.top_bar.invalid_setting'))
        elif kind == 'plugin':
            # A plugin's item (docs/PLUGINS.md): it says itself what it shows, and shows nothing on a screen without it.
            if set(item) - {'type', 'item', 'content'} or 'item' not in item:
                raise ValueError(t('addon.errors.top_bar.unknown_setting'))
            if not plugin_tile(item.get('item')) or item.get('content', 'all') not in PLUGIN_ITEM_CONTENTS:
                raise ValueError(t('addon.errors.top_bar.invalid_setting'))
            # Its icon alone is the one choice kept: an item without `content` shows all, and stays one an app before
            # 0.4.87 reads, so a backup of the app from before still starts.
            clean = {'type': 'plugin', 'item': item['item'], **({'content': 'icon'} if item.get('content') == 'icon' else {})}
        elif kind == 'entity':
            if set(item) - {'type', 'entity', 'content', 'icon', 'show'}:
                raise ValueError(t('addon.errors.top_bar.unknown_setting'))
            if not header_entity(item.get('entity')):
                raise ValueError(t('addon.errors.top_bar.entity'))
            clean = {'type': 'entity', 'entity': item['entity'], 'content': item.get('content', 'state'),
                     'icon': item.get('icon', 'auto'), 'show': item.get('show', 'always')}
            if clean['content'] not in HEADER_CONTENTS or clean['show'] not in HEADER_SHOWS:
                raise ValueError(t('addon.errors.top_bar.invalid_setting'))
            if not (clean['icon'] in ('auto', 'none') or tile_icons.known(clean['icon'])):
                raise ValueError(t('addon.errors.choose_icon'))
            # An item that shows its icon alone needs one.
            if clean['content'] == 'icon' and clean['icon'] == 'none':
                raise ValueError(t('addon.errors.choose_icon'))
        else:
            raise ValueError(t('addon.errors.top_bar.unknown_item'))
        key = json.dumps(clean, sort_keys=True)
        if key in seen:
            raise ValueError(t('addon.errors.top_bar.twice'))
        seen.add(key)
        items.append(clean)
    return {'items': items}
