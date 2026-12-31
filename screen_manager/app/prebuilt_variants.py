"""Which prebuilt firmware there is (docs/PREBUILT.md): one for every version of a screen the project recommends, so one
for each model of its family (a Guition 10.1 with an older chip) and one for each part it is sold with (a SenseCAP with
the GX or the DX panel), and each of those again for every edition its board names in boards.yaml (`prebuilt: {full:
[voice_assist, tap_sound]}`: the standard firmware with these plugins on top). tools/prebuilt.py builds these and the app
asks for them by the same key, so a line in boards.yaml is all a new one takes. Standard library only.
"""
from typing import NamedTuple


class Variant(NamedTuple):
    board: str
    parts: dict           # {substitution: value} of the parts it is sold with
    edition: str = None   # None: the standard firmware
    adds: tuple = ()      # the plugins this edition has on top of the standard ones


def family(shape):
    """The screens New screen shows as one, with its versions behind it (web/src/model/installer.ts, familyKey)."""
    return shape['catalog']['name'], shape['catalog']['inch'], shape.get('chip'), shape['width'], shape['height']


def boards(shapes):
    """The boards with prebuilt firmware: every model of a recommended screen, if its flash has room for a passport."""
    own = {key: shape for key, shape in shapes.items() if shape.get('board') == key and 'own' not in shape}
    wanted = {family(shape) for shape in own.values() if shape['catalog'].get('recommended')}
    return [key for key, shape in own.items() if family(shape) in wanted and not shape.get('wide_slots')]


def editions(shape):
    """{name: [plugin]} of the editions a board has beside the standard firmware."""
    return shape['catalog'].get('prebuilt') or {}


def key(board, shape, picked=None, edition=None):
    """The name of the firmware for a board with these parts: `sensecapd1`, `sensecapd1-dx`, `reterminald1001-full`. A part
    that is the usual one (the first of its options), or one the board does not know, is not named. An edition the board
    does not have is a KeyError: nobody gets another firmware than the one they chose."""
    offered = shape['catalog'].get('choices') or {}
    other = [str(picked[name]).lower() for name, options in offered.items()
             if (picked or {}).get(name) in options[1:]]
    if edition is not None and edition not in editions(shape):
        raise KeyError(edition)
    return '-'.join([board, *other, *([edition] if edition else [])])


def variants(shapes):
    """{key: Variant} of every firmware to build."""
    out = {}
    for board in boards(shapes):
        shape, picks = shapes[board], [{}]
        for name, options in (shape['catalog'].get('choices') or {}).items():
            picks = [{**pick, name: option} for pick in picks for option in options]
        for pick in picks:
            for edition, adds in {None: (), **editions(shape)}.items():
                out[key(board, shape, pick, edition)] = Variant(board, pick, edition, tuple(adds))
    return out
