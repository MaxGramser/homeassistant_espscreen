"""A Home Assistant action a tile, a key or a favourite carries, small enough for the screen's messages."""
import json
import re

from i18n import t
from core.media_readings import plex_item, plex_picture
from core.tiles import ACTION_NAME


ACTION_FIELD = re.compile(r'[a-z0-9_]{1,32}')
TARGET_KEYS = frozenset(('entity_id', 'device_id', 'area_id', 'floor_id', 'label_id'))
ACTION_MAX_FIELDS = 8
ACTION_MAX_VALUE = 400
ACTION_MAX_BYTES = 800


def action_for_screen(value):
    """A tap's own action as the firmware sends it (0.2.58+): {"s": action, "d": [[key, text]], "t": [[key, template]]}."""
    pairs, templates = [], []
    for key, item in (value.get('data') or {}).items():
        if isinstance(item, str):
            pairs.append([key, item])
        else:
            templates.append([key, '{{ %s | from_json }}' % json.dumps(json.dumps(item, ensure_ascii=False, separators=(',', ':'), allow_nan=False), ensure_ascii=False)])
    act = {'s': value['action']}
    if pairs:
        act['d'] = pairs
    if templates:
        act['t'] = templates
    return act


# A favourite's own options (app 0.4.42): what it plays, as Home Assistant's library names it, and on which speaker.
# Since app 0.4.84 also its own shuffle ('on', 'off') and repeat ('off', 'all', 'one', Home Assistant's repeat_set), set
# as it starts; without one the player keeps its own.
FAVORITE_OWN = ('play', 'speaker', 'shuffle', 'repeat')
FAVORITE_SHUFFLES = ('on', 'off')
FAVORITE_REPEATS = ('off', 'all', 'one')
FAVORITE_KINDS = ('playlist', 'album', 'artist', 'track', 'podcast', 'episode', 'channel', 'genre', 'directory', 'music')


def validate_favorite(value):
    """What a favourite plays as it is stored: Home Assistant's content id and type, the title and picture its library
    gave, and the class of thing it is. ValueError when it is not one."""
    if not isinstance(value, dict) or set(value) - {'id', 'type', 'title', 'thumb', 'class'}:
        raise ValueError(t('addon.errors.layout.invalid_setting', setting='play'))
    clean = {}
    for key, limit, needed in (('id', 400, True), ('type', 64, True), ('title', 80, True), ('thumb', 600, False), ('class', 32, False)):
        item = value.get(key)
        if item is None and not needed:
            continue
        if not isinstance(item, str) or not item.strip() or len(item.encode()) > limit:
            raise ValueError(t('addon.errors.layout.invalid_setting', setting='play'))
        clean[key] = item
    if clean.get('thumb') and plex_picture(clean['id']):
        clean['thumb'] = plex_picture(clean['id'])  # one stored before app 0.4.133 has the Plex server's own address
    thumb = clean.get('thumb')
    if thumb and not plex_item(thumb) and not (thumb.startswith('https://') or thumb.startswith('http://') or thumb.startswith('/api/media_player_proxy/')):
        raise ValueError(t('addon.errors.layout.invalid_setting', setting='play'))
    return clean


def validate_tap_action(value):
    """The stored form of a tap's own action; ValueError with what to change."""
    if not isinstance(value, dict) or set(value) - {'action', 'data'}:
        raise ValueError(t('addon.errors.tap_action.choose'))
    name, data = value.get('action'), value.get('data', {})
    if not isinstance(name, str) or len(name) > 64 or not ACTION_NAME.fullmatch(name):
        raise ValueError(t('addon.errors.tap_action.choose'))
    if not isinstance(data, dict) or len(data) > ACTION_MAX_FIELDS:
        raise ValueError(t('addon.errors.tap_action.fields_max', n=ACTION_MAX_FIELDS))
    for key in data:
        if not isinstance(key, str) or not ACTION_FIELD.fullmatch(key) or key in TARGET_KEYS:
            raise ValueError(t('addon.errors.tap_action.field_not_allowed', field=key))
    clean = {'action': name, **({'data': dict(data)} if data else {})}
    try:
        act = action_for_screen(clean)
        size = len(json.dumps(act, ensure_ascii=False, separators=(',', ':'), allow_nan=False).encode())
    except (TypeError, ValueError):
        raise ValueError(t('addon.errors.tap_action.unsendable')) from None
    if size > ACTION_MAX_BYTES or any(len(item[1].encode()) > ACTION_MAX_VALUE for item in act.get('d', []) + act.get('t', [])):
        raise ValueError(t('addon.errors.tap_action.too_long'))
    return clean
