"""The boards New screen offers, from the catalog (boards.yaml, generated into boards.json). tests/test_board_catalog.py,
tests/test_esphome_floor.py."""
import re

import build_cache
from core import BOARD_KEYS, SHAPES, inks_at_first

# What New screen offers, board by board in the catalog's order (boards.yaml, written into boards.json with what each
# board's files say): what it is called and printed on it, how far it has been tried, its glass (canvas, density,
# the size in inches) and the two ways it can hang with the cells of a page for each, what it can do, and the choices
# made when a screen of it is built. The editor draws the whole choice from this, so no board is written into the
# page's code or its translations. A board whose glass is square has the same entry twice and the editor leaves the
# orientation out; the shapes of a board a screen is already built from travel with that screen instead
# (core.shape_of).
def _board_choice(shape):
    return {'square': shape['width'] == shape['height'], 'orientations': shape.get('orientations', {}),
            'width': shape['width'], 'height': shape['height'], 'dpi': shape.get('dpi'), 'look': shape.get('look', 'standard'),
            'camera': bool(shape.get('camera')), 'dimmable': shape.get('dimmable', True),
            'can_standby': shape.get('can_standby', True), 'chip': shape.get('chip'),
            # Whether it opens a Wi-Fi hotspot when it cannot reach its network (app 0.4.32): New screen says what to do.
            'hotspot': shape.get('hotspot', True),
            # How many tiles and pages a screen of it takes (firmware 0.34.0+, boards.json): New screen says so.
            'max_tiles': shape.get('max_tiles', 64), 'max_pages': shape.get('max_pages', 8),
            # Its fonts and its grid's sizes (boards.json): a preview screen made of it draws its mockup with them, as
            # the editor draws a real screen of the board (app 0.4.74).
            'fonts': shape.get('fonts', {}), 'spacing': shape.get('spacing', {}),
            **({'form': shape['form']} if 'form' in shape else {}),
            # The inks a new screen of it prints with (core.inks_at_first, docs/PAPER.md): 2 or 4 for e-paper, 0 for a
            # glass that is lit. A preview screen made of it shows its Preview as that glass prints it
            # (web/src/stores/screen.ts inksOf).
            'inks': inks_at_first(shape),
            **shape.get('catalog', {})}

BOARD_CHOICES = {board: _board_choice(SHAPES[board]) for board in BOARD_KEYS}


def _version(text):
    return tuple(int(part) for part in re.findall(r'\d+', text or '')[:3])


def offered(running=None):
    """The boards New screen offers: every board of the catalog this app's own ESPHome can build. A board states the
    oldest ESPHome that builds it (boards.json `esphome`, its files' `min_version`), and one that asks for a newer
    ESPHome than this app runs is left out, since its build would only end in ESPHome's refusal. `running` is this
    app's ESPHome ("2026.9.0"); when nobody can say which it is, every board is offered."""
    have = _version(build_cache.esphome_version() if running is None else running)
    # And, after those, the boards someone added (docs/OWN_BOARDS.md).
    choices = {**BOARD_CHOICES, **{board: _board_choice(shape) for board, shape in SHAPES.items() if 'own' in shape}}
    return {board: choice for board, choice in choices.items()
            if not have or have >= _version(SHAPES[board].get('esphome'))}
