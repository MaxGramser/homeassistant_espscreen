"""Which prebuilt firmware there is (docs/PREBUILT.md): one for every version of a screen the project recommends, so one
for each model of its family (a Guition 10.1 with an older chip) and one for each part it is sold with (a SenseCAP with
the GX or the DX panel). tools/prebuilt.py builds these and the app asks for them by the same key. Standard library only.
"""


def family(shape):
    """The screens New screen shows as one, with its versions behind it (web/src/model/installer.ts, familyKey)."""
    return shape['catalog']['name'], shape['catalog']['inch'], shape.get('chip'), shape['width'], shape['height']


def boards(shapes):
    """The boards with prebuilt firmware: every model of a recommended screen, if its flash has room for a passport."""
    own = {key: shape for key, shape in shapes.items() if shape.get('board') == key and 'own' not in shape}
    wanted = {family(shape) for shape in own.values() if shape['catalog'].get('recommended')}
    return [key for key, shape in own.items() if family(shape) in wanted and not shape.get('wide_slots')]


def key(board, shape, picked=None):
    """The name of the firmware for a board with these parts: `sensecapd1`, `sensecapd1-dx`. A part that is the usual one
    (the first of its options), or one the board does not know, is not named."""
    offered = shape['catalog'].get('choices') or {}
    other = [str(picked[name]).lower() for name, options in offered.items()
             if (picked or {}).get(name) in options[1:]]
    return '-'.join([board, *other])


def variants(shapes):
    """{key: (board, {substitution: value})} of every firmware to build."""
    out = {}
    for board in boards(shapes):
        picks = [{}]
        for name, options in (shapes[board]['catalog'].get('choices') or {}).items():
            picks = [{**pick, name: option} for pick in picks for option in options]
        for pick in picks:
            out[key(board, shapes[board], pick)] = (board, pick)
    return out
