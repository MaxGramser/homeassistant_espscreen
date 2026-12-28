"""The button tile (screen.button, docs/BUTTON.md): a key on the screen that does what its tap and its hold say.

A press is up to three things in one order: a Home Assistant action, then something of the screen's own (back, home,
standby, settings), then a page. The page and the screen's own the screen does by itself; the action stays here in the
app, which the screen tells of a press (the event `esphome.screen_button`, with the tile's key) and which runs the
action it keeps for that tile. So an action of any size, with any data, costs the screen nothing.

Stored (a tile's `button` option): {"tap": PRESS, "hold": PRESS, "ask": bool, "color": NAME, "bold": bool, "align": "left",
"size": "l", "icon_size": "l"}, PRESS being
{"action": "domain.action", "target": "entity_id", "data": {...}, "local": "back", "page": 3}, every part optional but
one. In a page document the page is the page's id; flat, as here, its number from 1. `ask` makes a tap ask a second tap
first (a garage door, the alarm). `color` is one of Home Assistant's theme colours by name (COLORS), none for the
screen's neutral key, as a pastel of it unless `bold` (the colour itself); the screen picks words that read on it
(theme_lit.h, cap). `align`: where the icon and the words
stand, "left" or "right", the middle without it. `size`: how large its name is, one of the text steps every screen has
(SIZES: the tile name's, the headline, the large value, and the large title on a board with one, elsewhere the large
value); without it the screen chooses. On the wire (firmware with the hello feature `button`): `bt` and `bh`
(button_press.h), `ask`, `kc` (the colour as a number), `bold`, `al`, `ts` (the size; firmware before 0.75.0 reads past
it), `is` (a large icon; older firmware reads past it), `bi` (its photo's id: the screen asks for the picture of its tile, button_images.py), and `bk`, the tile's key the
screen sends back.

Every other tile can have the same presses in the same option (docs/BUTTON.md, "On any other tile"): {"tap": PRESS, "hold":
PRESS, "ask": bool}, at least one of the two, none of a button's look. What it leaves out stays the tile's own. A tile of
an entity knows three more of the screen's own (TILE_LOCALS): `card`, the tile's own card; `toggle`, its own On / off; and
`none`, nothing. On the wire they are the same words, to a screen whose hello says `tile_press`.

A screen without the feature gets a button that only goes to a page as the Go to page tile (screen.page_<n>), which every
firmware since 0.2.62 draws, and no other button: it could not do what it says."""
import json
import re

from i18n import t
import meter

FEATURE = 'button'
TILE_FEATURE = 'tile_press'
EVENT = 'esphome.screen_button'
ENTITY = 'screen.button'
PRESSES = ('tap', 'hold')
LOCALS = ('back', 'home', 'standby', 'settings')
# What a press can do on any other tile besides: `none` on all of them, its card and its own switch on an entity's.
TILE_LOCALS = ('card', 'toggle', 'none')
ALIGNS = ('left', 'right')
# How large a button's name is (button_view.cpp, layout): the tile name's step, the headline, the large value, the large
# title. Without one the screen chooses: the tile name's, and the headline on a key two rows tall where the name fits.
SIZES = ('s', 'm', 'l', 'xl')
# Its icon large (button_view.cpp, layout): the big icon font, which carries every icon on a board with more than 4 MB of
# flash (packages/features/large-icons.yaml). Without it the icon has the size of a tile's icon.
LARGE_ICON = 'l'
# A button's colours: Home Assistant's theme colours (meter.COLORS, its frontend's THEME_COLORS), and pure white and pure
# black, which Home Assistant's list has too.
COLORS = {**meter.COLORS, 'white': 0xFFFFFF, 'black': 0x000000}
PURE = ('white', 'black')
IMAGE_ID = re.compile(r'[0-9a-f]{16}\Z')
ACTION_NAME = re.compile(r'[a-z0-9_]+\.[a-z0-9_]+\Z')
ENTITY_ID = re.compile(r'[a-z0-9_]+\.[a-z0-9_]+\Z')
FIELD = re.compile(r'[a-z0-9_]{1,32}\Z')
TARGET_KEYS = frozenset(('entity_id', 'device_id', 'area_id', 'floor_id', 'label_id'))
MOST_FIELDS = 16
MOST_BYTES = 4096


def _error(setting='button'):
    return ValueError(t('addon.errors.layout.invalid_setting', setting=setting))


def _press(value, pages, locals_=LOCALS):
    if not isinstance(value, dict) or not value or set(value) - {'action', 'target', 'data', 'local', 'page'}:
        raise _error()
    clean = {}
    if 'action' in value:
        name = value['action']
        if not isinstance(name, str) or len(name) > 64 or not ACTION_NAME.fullmatch(name):
            raise ValueError(t('addon.errors.tap_action.choose'))
        clean['action'] = name
        if 'target' in value:
            target = value['target']
            if not isinstance(target, str) or len(target) > 120 or not ENTITY_ID.fullmatch(target):
                raise _error('target')
            clean['target'] = target
        data = value.get('data', {})
        if not isinstance(data, dict) or len(data) > MOST_FIELDS:
            raise ValueError(t('addon.errors.tap_action.fields_max', n=MOST_FIELDS))
        for key in data:
            if not isinstance(key, str) or not FIELD.fullmatch(key) or key in TARGET_KEYS:
                raise ValueError(t('addon.errors.tap_action.field_not_allowed', field=key))
        try:
            if len(json.dumps(data, ensure_ascii=False, allow_nan=False).encode()) > MOST_BYTES:
                raise ValueError(t('addon.errors.tap_action.too_long'))
        except TypeError:
            raise ValueError(t('addon.errors.tap_action.unsendable')) from None
        if data:
            clean['data'] = dict(data)
    elif 'target' in value or 'data' in value:
        raise _error()
    if 'local' in value:
        if value['local'] not in locals_:
            raise _error()
        clean['local'] = value['local']
    if 'page' in value:
        page = value['page']
        if type(page) is not int or not 1 <= page <= pages:
            raise ValueError(t('addon.errors.pages.page_missing'))
        if 'local' in clean:
            raise _error()
        clean['page'] = page
    if not clean or (clean.get('local') in TILE_LOCALS and 'action' in clean):
        raise _error()
    return clean


def validate(value, pages):
    """The stored form of a button's presses; ValueError with what to change. `pages`: how many pages the screen holds."""
    if not isinstance(value, dict) or set(value) - {'tap', 'hold', 'ask', 'color', 'bold', 'align', 'size', 'icon_size', 'image'} or 'tap' not in value:
        raise _error()
    clean = {press: _press(value[press], pages) for press in PRESSES if press in value}
    if 'color' in value:
        if value['color'] not in COLORS:
            raise _error('color')
        clean['color'] = value['color']
    if 'bold' in value:
        # Pure white and pure black are themselves already: bold says nothing for them.
        if type(value['bold']) is not bool or (value['bold'] and ('color' not in clean or clean['color'] in PURE)):
            raise _error('bold')
        if value['bold']:
            clean['bold'] = True
    # A photo of its own (button_images.py): its id; a board that draws pictures shows it on the key's face.
    if 'image' in value:
        if not isinstance(value['image'], str) or not IMAGE_ID.fullmatch(value['image']):
            raise _error('image')
        clean['image'] = value['image']
    if 'align' in value:
        if value['align'] not in ALIGNS:
            raise _error('align')
        clean['align'] = value['align']
    if 'size' in value:
        if value['size'] not in SIZES:
            raise _error('size')
        clean['size'] = value['size']
    if 'icon_size' in value:
        if value['icon_size'] != LARGE_ICON:
            raise _error('icon_size')
        clean['icon_size'] = value['icon_size']
    if 'ask' in value:
        if type(value['ask']) is not bool:
            raise _error('ask')
        if value['ask']:
            clean['ask'] = True
    return clean


def validate_tile(value, pages, own=True):
    """The stored form of the presses of a tile that is no button; ValueError with what to change. `own`: the tile is one of
    a Home Assistant entity, with a card and a switch of its own."""
    if not isinstance(value, dict) or not value or set(value) - {'tap', 'hold', 'ask'}:
        raise _error()
    locals_ = LOCALS + (TILE_LOCALS if own else ('none',))
    clean = {press: _press(value[press], pages, locals_) for press in PRESSES if press in value}
    if not clean:
        raise _error()
    if 'ask' in value:
        if type(value['ask']) is not bool:
            raise _error('ask')
        # Asking first is the tap's: a hold is no accident, and a tap that does nothing has nothing to ask.
        if value['ask'] and 'tap' in clean and clean['tap'] != {'local': 'none'}:
            clean['ask'] = True
    return clean


def toggles(tile):
    """Whether one of a tile's presses is its own On / off, which Home Assistant has to offer for its entity."""
    presses = (tile.get('options') or {}).get('button') if tile.get('entity') != ENTITY else None
    return isinstance(presses, dict) and any((presses.get(press) or {}).get('local') == 'toggle' for press in PRESSES)


def page_only(button):
    """The page a button goes to and nothing else (as the Go to page tile does), or 0."""
    tap = (button or {}).get('tap') or {}
    if set(tap) == {'page'} and 'hold' not in button and not button.get('ask'):
        return tap['page']
    return 0


def _words(press):
    parts = []
    if press.get('action'):
        parts.append('e')
    if press.get('local'):
        parts.append(press['local'])
    if press.get('page'):
        parts.append(f"p{press['page']}")
    return '+'.join(parts)


def wire(button, key):
    """What the screen is sent of a button (with the feature `button`)."""
    out = {'bk': str(key)}
    if button.get('tap'):
        out['bt'] = _words(button['tap'])
    if button.get('hold'):
        out['bh'] = _words(button['hold'])
    if button.get('ask'):
        out['ask'] = True
    if button.get('color') in COLORS:
        out['kc'] = COLORS[button['color']]
        if button.get('bold'):
            out['bold'] = True
    if button.get('align') in ALIGNS:
        out['al'] = button['align']
    if button.get('size') in SIZES:
        out['ts'] = button['size']
    if button.get('icon_size') == LARGE_ICON:
        out['is'] = LARGE_ICON
    if button.get('image'):
        out['bi'] = button['image']
    return out


def call(press):
    """The Home Assistant action of a press as Home Assistant's call_service takes it: (domain, service, data, target),
    or None for a press without one."""
    if not press or not press.get('action'):
        return None
    domain, service = press['action'].split('.', 1)
    target = {'entity_id': press['target']} if press.get('target') else None
    return domain, service, dict(press.get('data') or {}), target


def pages_to_ids(button, page_ids):
    """A stored button's page numbers as the page document keeps them (the pages' ids)."""
    out = json.loads(json.dumps(button))
    for press in PRESSES:
        if press in out and 'page' in out[press]:
            n = out[press]['page']
            if not 1 <= n <= len(page_ids):
                raise ValueError(t('addon.errors.pages.page_missing'))
            out[press]['page'] = page_ids[n - 1]
    return out


def ids_to_pages(button, page_indexes):
    """A page document's button with its pages' ids as page numbers, counted from 1."""
    if not isinstance(button, dict):
        return button
    out = json.loads(json.dumps(button))
    for press in PRESSES:
        if isinstance(out.get(press), dict) and 'page' in out[press]:
            page = out[press]['page']
            if page not in page_indexes:
                raise ValueError(t('addon.errors.pages.page_missing'))
            out[press]['page'] = page_indexes[page] + 1
    return out


def _without_presses(tile):
    """A tile with presses of its own choice as a screen without `tile_press` gets it: the nearest tap that firmware knows.
    An action on the tile's own entity is its Perform action, its card and its switch have a tap of their own. A press it
    cannot do opens the tile's card, never the tile's usual tap: where someone chose a page, or a question first, a light
    must not switch. Its hold is the tile's own."""
    from core.actions import validate_tap_action   # core reads this module as it loads
    options = {k: v for k, v in tile['options'].items() if k != 'button'}
    tap = tile['options']['button'].get('tap')
    entity = tile['entity']
    if tap and not entity.startswith(('screen.', 'plugin:')):
        own = 'detail'
        if not tile['options']['button'].get('ask'):
            own = {'toggle': 'toggle', 'none': 'none'}.get(tap.get('local'), 'detail')
            if set(tap) <= {'action', 'target', 'data'} and tap.get('target') == entity:
                try:
                    options['action'] = validate_tap_action({k: v for k, v in tap.items() if k != 'target'})
                    own = 'action'
                except ValueError:   # more than that firmware's message holds
                    pass
        options['tap'] = own
    return {**tile, 'options': options}


def for_screen(tile, features):
    """A tile as this screen gets it: a button as it is to a screen that draws buttons (its hello says `button`; None:
    the editor's preview, which runs the newest firmware), else the Go to page tile of the page it only goes to, or a
    Go to page tile that does nothing, which shows its name and icon: a screen that cannot do what a button says shows it
    still, and refusing it would refuse the whole layout."""
    if tile.get('entity') != ENTITY:
        presses = (tile.get('options') or {}).get('button')
        return tile if not presses or features is None or TILE_FEATURE in features else _without_presses(tile)
    if features is None or FEATURE in features:
        return tile
    options = {k: v for k, v in (tile.get('options') or {}).items() if k != 'button'}
    page = page_only((tile.get('options') or {}).get('button'))
    if not page:
        page, options = 1, {**options, 'tap': 'none'}
    return {**tile, 'entity': f'screen.page_{page}', 'options': options}
