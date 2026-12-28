"""The screensaver on the screen's own settings page (module saver_menu, boards with 8 MB of flash or more; docs/SCREENSAVER.md,
"On the screen itself").

The app keeps the screensaver's choice (screen_saver.py), and the editor's Screensaver card changes all of it. A screen whose
hello says `saver_menu` gets a card under Standby & night for the few things you want to change standing in front of it:
Show in standby, the step it shows first, and the face of each step that has more than one. This module says what that
card holds for one screen (`offer`), what the screen is sent (`message`) and what a tap changes (`apply`).

What the card offers is what the screen can show: a step only once the editor set it up (a player, a folder, a camera; the
clock always) and only where the board draws it, a face only where the screen has it (the clock's faces of the module
clock_faces, a plugin's face only on a screen that runs the plugin). A row with one option has nothing to choose and is
left out. The options keep one order, whatever is chosen, so a tap never moves the words under the finger.

The screen sends a tap as the event `esphome.screen_saver_choice` with its inbox and session, the row's key `k` and the
value `v`; `apply` takes only an option this screen was offered, so a stale tap or a made-up event changes nothing."""
from dataclasses import dataclass, field
import json

import drawn_text
import page_delivery
import screen_saver

FEATURE = 'saver_menu'
EVENT = 'esphome.screen_saver_choice'
SHOW = 'show'
# The rows of choices, in the order the card shows them: the step that goes first, and the choice's field of each face.
FIRST, FACE, MEDIA_FACE, PHOTOS_FACE = 'first', 'face', 'media_face', 'photos_face'
# The clock's faces of the module clock_faces, after the digital clock every screen has.
DRAWN_FACES = tuple(face for face in screen_saver.FACES if face not in ('digital', screen_saver.SKY, *screen_saver.LIBRARY_FACES))
# The caps the screen keeps of a menu (saver_menu.h): more options than these are not sent.
MAX_OPTIONS = 12
# A screen with the clock library (its hello says clock_library, firmware 0.60.0+) keeps more: the library's faces.
LIBRARY_MAX_OPTIONS = 20
# The bytes of a word the screen keeps (saver_menu.h, WORDS_BYTES): a plugin's name past it is cut here, as the screen
# would, and in the letters the screen can draw.
WORDS_BYTES = 48
# The card's room on the wire: one message of the session, less what the session adds on the way (as a plugin tile's
# room, plugins.ENVELOPE). A card past it loses the last options that are not chosen, the plugins' faces first.
ENVELOPE = 128
MESSAGE_BYTES = page_delivery.MAX_MESSAGE - ENVELOPE


@dataclass(frozen=True)
class Screen:
    """What one screen can show, from its board and its hello: `pictures` (a board that draws them: the music, the photos
    and the camera), `photos` (its hello says saver_photos), `faces` (it says clock_faces) and `plugins`, the savers of
    the plugins it runs by their key, each with the step it stands in for (`clock`, `media`, `photos`) or `own`."""
    pictures: bool = False
    photos: bool = False
    faces: bool = False
    plugins: dict = field(default_factory=dict)
    library: bool = False
    skies: bool = False  # its hello says weather_sky: the weather behind the clock


@dataclass(frozen=True)
class Row:
    """A row of choices: its key, the ids of its options in the card's order, and the one chosen ('' for none)."""
    key: str
    options: tuple
    chosen: str


def _steps(choice, screen):
    """The steps this screen can show first: the core's in their own order, then the plugins' steps the editor put in
    the order, by their key."""
    set_up = {
        'media': screen.pictures and bool(screen_saver.players(choice)),
        'photos': screen.pictures and screen.photos and bool((choice.get('photos') or {}).get('source')),
        'camera': screen.pictures and bool(choice.get('camera')),
        'clock': True,
    }
    steps = [kind for kind in screen_saver.KINDS if set_up[kind]]
    steps += sorted(key for key in choice.get('order') or () if screen.plugins.get(key) == 'own')
    return steps


def _faces(screen, step):
    """The plugins' faces of a step this screen runs, by their key."""
    return sorted(key for key, stands_for in screen.plugins.items() if stands_for == step)


def offer(choice, screen):
    """The rows of choices the card holds for this screen, each with at least two options."""
    rows = []
    steps = _steps(choice, screen)
    first = next((kind for kind in choice.get('order') or () if kind in steps and kind not in choice.get('off', ())), '')
    rows.append(Row(FIRST, tuple(steps), first))
    clock = ('digital', *(DRAWN_FACES if screen.faces else ()), *(screen_saver.LIBRARY_FACES if screen.library else ()),
             *((screen_saver.SKY,) if screen.skies else ()),
             *_faces(screen, 'clock'))
    rows.append(Row(FACE, clock, choice.get('face') if choice.get('face') in clock else 'digital'))
    if 'media' in steps:
        media = ('', *_faces(screen, 'media'))
        rows.append(Row(MEDIA_FACE, media, choice.get('media_face') if choice.get('media_face') in media else ''))
    if 'photos' in steps:
        photos = ('', *_faces(screen, 'photos'))
        rows.append(Row(PHOTOS_FACE, photos, choice.get('photos_face') if choice.get('photos_face') in photos else ''))
    cap = LIBRARY_MAX_OPTIONS if screen.library else MAX_OPTIONS
    return [Row(row.key, _capped(row.options, row.chosen, cap), row.chosen) for row in rows if len(row.options) >= 2]


def _capped(options, chosen, cap=MAX_OPTIONS):
    """The first `cap` options, the chosen one among them wherever it stood."""
    if len(options) <= cap or chosen not in options[cap - 1:]:
        return options[:cap]
    return (*options[:cap - 1], chosen)


def message(choice, screen, words, names):
    """The op "saver_menu" for this screen. `words(key)` is a word of addon.screen.saver in the screen's language, and
    `names` the name of each plugin's saver in it, by its key. It stays within MESSAGE_BYTES."""
    said = lambda text: drawn_text.words(text, WORDS_BYTES)
    rows = offer(choice, screen)
    options = [[[option, said(_option_words(row.key, option, words, names))] for option in row.options] for row in rows]

    def card():
        return {'op': 'saver_menu', 't': said(words('title')), 'sw': said(words(SHOW)), 's': 1 if choice.get('show') else 0,
                'r': [{'k': row.key, 'n': said(words(row.key)), 'o': listed,
                       'c': next((i for i, (option, _) in enumerate(listed) if option == row.chosen), -1)}
                      for row, listed in zip(rows, options) if len(listed) >= 2]}
    made = card()
    while _size(made) > MESSAGE_BYTES and _drop_one(rows, options):
        made = card()
    return made


def _size(message):
    return len(json.dumps(message, ensure_ascii=False, separators=(',', ':')).encode())


def _drop_one(rows, options):
    """Takes the last option that is not chosen (and not a row's first) from the row with the most; False when no row
    has one to spare."""
    spare = [i for i, row in enumerate(rows)
             if any(option != row.chosen for option, _ in options[i][1:])]
    if not spare:
        return False
    i = max(spare, key=lambda i: len(options[i]))
    last = max(n for n, (option, _) in enumerate(options[i]) if n > 0 and option != rows[i].chosen)
    del options[i][last]
    return True


def _option_words(row, option, words, names):
    if screen_saver.plugin_key(option):
        return names.get(option) or option
    if row == FIRST:
        return words(f'kinds.{option}')
    return words(f'faces.{option}') if option else words('standard')


def apply(choice, screen, key, value):
    """The choice after a tap on the card, or None when the tap names nothing this screen was offered."""
    if not isinstance(key, str) or not isinstance(value, str):
        return None
    changed = dict(choice)
    if key == SHOW:
        if value not in ('0', '1'):
            return None
        changed['show'] = value == '1'
        return screen_saver.validate(changed)
    row = next((row for row in offer(choice, screen) if row.key == key), None)
    if row is None or value not in row.options:
        return None
    if key == FIRST:
        # The step goes first and is on: the rest keep their order and whether they are on.
        changed['order'] = [value, *(kind for kind in choice['order'] if kind != value)]
        changed['off'] = [kind for kind in choice.get('off', ()) if kind != value]
    else:
        changed[key] = value
    return screen_saver.validate(changed)
