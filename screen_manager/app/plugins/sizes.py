"""How much of a plugin's data goes to a screen: a message is at most 4 KB, and what does not fit is shortened by one
rule."""
import json

import core
import plugin_fetch

X_BUDGET = 2600               # bytes of a tile's data on the wire: the message carries more and stays under 4 KB

# What a tile's message holds besides its own fields on the way (session, sequence, revision, slot, the "x" key): its
# data gets what is left of the 4 KB after the message and this, at most X_BUDGET (0.12: a tile's options take up to
# pm.OPTIONS_BYTES of it).
ENVELOPE = 128

# How far lists are shortened, each to the same length from the end, until an answer or a tile's entity fits its bytes:
# first not at all, then a day of quarters twice, once, half a day.
LIST_STEPS = (None, 192, 96, 48, 24, 16, 12, 8, 4, 2, 1, 0)


def json_size(value):
    return len(json.dumps(value, separators=(',', ':'), ensure_ascii=False).encode())


def bounded(value, limit=3200, mapped=False):
    """An answer for a screen within `limit` bytes of JSON: lists shortened from the end until it fits, each to the same
    length. A screen's message is at most 4 KB with everything around it. Bytes decide, not a count: 96 prices of a
    quarter of an hour fit whole.

    A text is bounded once, where its kind is known. `mapped`: the answer came through a map (a fetch's, or a command's
    `answers`), so every text in it is a field plugin_fetch.field_value bounded by its kind (a text at TEXT_BYTES, an
    address `as: url` whole up to URL_BYTES) and stays as it is. An answer as it came has no kinds: each text stops at
    TEXT_BYTES. Nothing here guesses a kind from what a text looks like (until 2026-11-15 an address was guessed here a
    second time, after a map had cut one the first time: the Plane radar's photo)."""
    def cut(node, items):
        if isinstance(node, str):
            return node if mapped else core.short(node, plugin_fetch.TEXT_BYTES)
        if isinstance(node, list):
            return [cut(child, items) for child in (node if items is None else node[:items])]
        if isinstance(node, dict):
            return {str(key)[:32]: cut(child, items) for key, child in list(node.items())[:24]}
        return node if isinstance(node, (int, float, bool)) or node is None else str(node)[:plugin_fetch.TEXT_BYTES]
    for items in LIST_STEPS:
        shaped = cut(value, items)
        if json_size(shaped) <= limit:
            return shaped
    return None


def fitted_data(data, budget):
    """A tile's data (the mapped answer of its fetch) within `budget` bytes: as many whole items as fit, the last going
    first; when it is its other lists that are too long (a day of prices beside a few fields), those shortened alike
    from the end (LIST_STEPS). {"wait": "too_large"} when not even that fits."""
    if not isinstance(data, dict):
        return data
    items = data.get('items') if isinstance(data.get('items'), list) else None
    for step in LIST_STEPS:
        shaped = {name: value[:step] if isinstance(value, list) and name != 'items' and step is not None else value
                  for name, value in data.items()}
        if items is None:
            if json_size(shaped) <= budget:
                return shaped
            continue
        if json_size({**shaped, 'items': []}) > budget:
            continue
        low, high = 0, len(items)        # the most whole items that fit: sizes only grow with them
        while low < high:
            middle = (low + high + 1) // 2
            if json_size({**shaped, 'items': items[:middle]}) <= budget:
                low = middle
            else:
                high = middle - 1
        return {**shaped, 'items': items[:low]}
    return {'wait': 'too_large'}


def shared(room, shapers):
    """The one rule by which the parts of a tile's `x` share its room (a tile's own entity, the entities its options
    chose, its fetch's data; a screensaver step's entity and data): the smallest take what they need and the rest is
    split alike among the larger, so a part of a hundred bytes (the place a radar stands on) always goes whole and two
    long ones (a sky of aircraft, a day of prices) each give way.

    `shapers`: one per part, shape(budget) -> the part as it lies in `x` (a dict of the keys it adds), fitted to
    `budget` bytes of JSON, its own {"wait": "too_large"} where its place is when nothing of it fits. Returns the parts
    in the order given. Each part is asked at most twice: once for its whole size, once for its share."""
    whole = [json_size(shape(1 << 30)) for shape in shapers]
    parts, left = [None] * len(shapers), room
    for at, index in enumerate(sorted(range(len(shapers)), key=whole.__getitem__)):
        share = left // (len(shapers) - at)
        parts[index] = shapers[index](share)
        left -= json_size(parts[index])
    return parts



