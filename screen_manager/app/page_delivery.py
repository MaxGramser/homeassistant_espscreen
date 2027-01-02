"""Protocol 2 compilation and one serialized, acknowledged sender per screen.

Only the add-on knows older protocols. New firmware receives a complete page
configuration through a bounded transaction, followed by value-only updates.
The document revision used for saving is separate from this content revision.
"""
import asyncio
from copy import deepcopy
import json
import logging
import re
import time

from core import (BAR_CARDS_FEATURE, sections_drawn, ENTITY_REPEAT_MIN_FIRMWARE, FIRMWARE_MAX_BAR_ITEMS, FIRMWARE_MAX_PAGES, FIRMWARE_MAX_TILES, FREE_PAGES_MIN_FIRMWARE,
                  NIGHTSTAND_MIN_FIRMWARE, STORE_MAX_BAR_ITEMS, STORE_MAX_PAGES, STORE_MAX_TILES, is_key, repeated_entities, sizes_on)
from page_layout import compile_tiles, fingerprint, grid_of_record, new_id, drawn_sections, placed_tiles, sections_of
from i18n import english
import page_icon
from screen_lock import FEATURE as LOCK_FEATURE
import tile_icons

PROTOCOL = 2
MAX_MESSAGE = 4096


LOG = logging.getLogger(__name__)


class DeliveryError(RuntimeError):
    """A transient transport failure. Retry from a new device-granted session."""


class Refused(DeliveryError):
    """The device refused deterministic input. Do not repeatedly reload it."""

    def __init__(self, message):
        super().__init__(message)
        self.message = message  # Retain a translated Text's key for later readers.


class Superseded(DeliveryError):
    """A newer saved document replaced this delivery target."""


def fits(message):
    return len(json.dumps(message, ensure_ascii=False, separators=(",", ":")).encode()) <= MAX_MESSAGE


def bounded(message):
    if not fits(message):
        raise Refused(english('addon.errors.too_large'))
    return message


def configuration(record, region, bar=(), sections=False, alarms=None):
    """Editor workspace and legacy device settings never change this revision. The tiles of the top bar a screen gets do
    (`bar`, core.BAR_CARDS_FEATURE): a screen that starts to take them gets the layout again with them. So do an alarm's
    choices from the Events page (`alarms`, alarm_screens: its code length and whether this screen wakes for it), which
    its tiles carry in their options: a change gives the screen its tiles again."""
    # A screen that starts to draw sections gets the layout again with them (`sections`, its hello); a layout without
    # sections keeps the revision it always had. So does one that starts to draw the console and the widget column.
    pages = record["layout"]["pages"]
    drawn = sections and any(sections_of(page) for page in pages)
    places = sections > 1 and any("place" in section for page in pages for section in sections_of(page))
    return fingerprint({"layout": record["layout"], "grid": record["sourceGrid"], "region": region,
                        **({"bar": [tile["entity"] for tile in bar]} if bar else {}), **({"sections": 2 if places else True} if drawn else {}),
                        **({"alarms": alarms} if alarms else {})})


def appearance_configuration(record, region, initial_tiles, **choices):
    """Separate paint-only fields without keeping another document on the board: the fingerprint of everything else, and
    the paint. Paint is what this takes out by name, the one thing the short edit carries (Delivery.repaint). All that is
    left makes the structure, by the same rule as the revision (configuration(), `choices` its other arguments): a choice
    that joins the revision sends the layout without being named here."""
    layout = deepcopy(record['layout'])
    appearance = {'title': layout.pop('title'), 'pages': [], 'tiles': []}
    index = 0
    for page_index, page in enumerate(layout['pages']):
        title = page['topbar'].pop('title')
        appearance['pages'].append({'p': page_index, 'title': title.get('text', '') if title['source'] == 'text' else ''})
        for tile, _, _ in placed_tiles(page):
            tile['appearance'].pop('label')
            background = tile['appearance'].pop('background', 'auto')
            appearance['tiles'].append({'i': index, 'name': initial_tiles[index]['name'], 'background': background})
            index += 1
    # The keys of a bedside clock follow the placed tiles, in the order compile_tiles gives them: a name is paint too.
    for page in layout['pages']:
        for tile, _, _ in placed_tiles(page):
            for child in tile.get('children', ()):
                child['appearance'].pop('label')
                appearance['tiles'].append({'i': index, 'name': initial_tiles[index]['name'], 'background': 'auto'})
                index += 1
    # A title may give its page another automatic icon in the Dock. The paint has no place for it, so the pages go again.
    icons = [dock_icon(page, page['id'] == layout['homePageId']) for page in record['layout']['pages']]
    return fingerprint({'rest': configuration({**record, 'layout': layout}, region, **choices), 'dock': icons}), appearance


def section_wire(page, sums=None, sections=2):
    """A page's sections as its message carries them to a screen that draws them (docs/PAGES.md "Sections"): [column,
    row, columns, rows, icon codepoint, title, summary, options] each, the summary as the add-on formatted its entity's
    state, the options as bits (1: the panel in contrast, 2: its tiles follow it, the whole section in the other look,
    4: the page's console, 16: on a light ground, 8: its widget column). `sections`: what the screen draws
    (core.sections_drawn)."""
    sums = sums or []
    return [[s["placement"]["column"], s["placement"]["row"], s["placement"]["columns"], s["placement"]["rows"],
             tile_icons.carried(s.get("icon")) or "", s.get("title", ""), sums[i] if i < len(sums) else "",
             (1 if s.get("contrast") else 0) | (2 if s.get("contrast") and s.get("contrastTiles") else 0)
             | {"console": 4, "widgets": 8}.get(s.get("place"), 0) | (16 if s.get("light") else 0)]
            for i, s in enumerate(sections_of(page)) if s in drawn_sections(page, sections)]


def dock_icon(page, home):
    """The codepoint of the icon the Dock shows for a page this screen has no icon of its own for (page_icon.py), or None:
    its own is there, or it is not in the Dock."""
    if tile_icons.carried(page.get("icon")) or not page_icon.in_dock(page):
        return None
    return tile_icons.carried(page_icon.automatic(page, home))


def page_message(page, index, items, *, initial, sections=False, sums=None, home=False):
    """`sections`: the screen draws sections (its hello names SECTIONS_FEATURE), so a page that has some says them; a
    page without any, and every page to any other screen, says what it always did. `home`: it is the Home page."""
    message = {"op": "page" if initial else "bar", "p": index, "items": items}
    if initial:
        title = page["topbar"]["title"]
        message.update(id=page["id"], title=title.get("text", "") if title["source"] == "text" else "",
                       home_control=bool(page["topbar"]["leading"]), excluded=page["navigation"]["excludeFromPagination"])
        # Only a page the Dock leaves out says so: every other page message stays as it was, and firmware from before
        # the Dock reads past the key.
        if page["navigation"].get("showInDock") is False:
            message["dock"] = False
        # The page's icon in the Dock: its own, or the one that fits its name and its tiles (firmware 0.87.0+, which
        # older firmware reads past). Its codepoint, as a tile's icon travels.
        icon, automatic = tile_icons.carried(page.get("icon")), dock_icon(page, home)
        if icon:
            message["icon"] = icon
        if automatic:
            message["dock_icon"] = automatic
        if drawn_sections(page, sections):
            message["sections"] = section_wire(page, sums, sections)
    return message


def sums_messages(pages, sums, previous, sections=2):
    """The pages whose section summaries changed since `previous`, one message each (op "sums")."""
    return [{"op": "sums", "p": i, "t": [text for text, s in zip(texts, sections_of(pages[i])) if s in drawn_sections(pages[i], sections)]}
            for i, texts in enumerate(sums) if i < len(pages) and drawn_sections(pages[i], sections) and (i >= len(previous) or previous[i] != texts)]


def tile_message(message, tile, *, initial, holders=None):
    """A key of a bedside clock (firmware 0.8.0+) is a tile without a cell: its first message names its clock by index
    (`in`, from `holders`, the placed tiles' indexes by entity) and its place under it (`k`) instead of a slot. So is a
    tile of the top bar (firmware 0.56.0+, core.BAR_CARDS_FEATURE): `bar` instead of a slot, and nothing else of its own."""
    message = deepcopy(message)
    message.pop("v", None)
    if initial:
        if is_key(tile):
            message.update(op="tile")
            message["in"], message["k"] = holders[tile["in"]], tile["key"]
        elif tile.get("bar"):
            message.update(op="tile", bar=1)
        else:
            message.update(op="tile", slot=tile["slot"])
        message.setdefault("o", {})
    else:
        message["op"] = "state"
        # HA may change an automatic icon with the entity's state. This is a
        # resolved value, separate from the saved icon choice in configuration.
        message["icon"] = message.pop("o", {}).get("icon", "")
    return message


# A screen whose hello names this takes a sensor's new state alone (op "value", firmware page_receiver.cpp): every message
# is an action Home Assistant's recorder keeps, so a sensor that reports every second costs a short line there instead of
# its tile's name, attributes and day of history each time (GitHub #539, docs/PAGES.md "A value alone").
SHORT_VALUES_FEATURE = "short_values"
SHORT_KEYS = ("state", "icon")


def short_value(message, held):
    """The op "value" in place of the state message `message`, when the screen holds `held` (the last state message it
    acknowledged for this tile) and the two differ only in the state and the icon; else None, and the whole message goes.
    Only a sensor's: what a finger controls goes whole, with what its wish waits for (docs/OPTIMISTIC.md)."""
    if (held is None or message.get("op") != "state" or held.get("op") != "state"
            or not str(message.get("entity", "")).startswith("sensor.")
            or any(message.get(key) != held.get(key) for key in set(message) | set(held) if key not in SHORT_KEYS)):
        return None
    out = {"op": "value", "i": message["i"], "entity": message["entity"], "state": message["state"]}
    if message.get("icon") != held.get("icon"):
        out["icon"] = message.get("icon", "")
    return out


def bar_value_messages(bars, previous, stride=FIRMWARE_MAX_BAR_ITEMS):
    """Send each changed resolved value once, with bounded explicit destinations.

    Pages still own their bars. Only identical rendered values share a packet;
    different formatting or colour choices remain independent. A target is
    page * stride + index: six, as every screen reads it, or the items a screen
    said its bar holds (firmware 0.34.0+), which the message then names (`w`).
    """
    grouped, replacements = {}, []
    for page, items in enumerate(bars):
        # Conditional visibility can change the number of rendered items without
        # a configuration edit. Replace that bar before addressing its slots.
        if page >= len(previous) or len(items) != len(previous[page]):
            replacements.append({"op": "bar", "p": page, "items": items})
            continue
        for index, item in enumerate(items):
            if page < len(previous) and index < len(previous[page]) and item == previous[page][index]:
                continue
            key = json.dumps(item, sort_keys=True, ensure_ascii=False, separators=(",", ":"))
            message = grouped.setdefault(key, {"op": "bar_value", "item": item, "targets": [],
                                               **({"w": stride} if stride != FIRMWARE_MAX_BAR_ITEMS else {})})
            message["targets"].append(page * stride + index)
    return [*replacements, *grouped.values()]


def prepare(inbox, record, region, values, bars, bar=(), sections=False, sums=None, alarms=None):
    """Compile and bound the entire transaction before persistence or delivery.

    Initial states are supplied by the caller so this pure boundary has no HA
    side effects. The real delivery also checks refreshed values here. `bar`:
    the tiles of the top bar for a screen that takes them, after every other.
    """
    revision = configuration(record, region, bar, alarms=alarms)
    tiles = compile_tiles(record["layout"], grid_of_record(record)) + list(bar)
    pages = record["layout"]["pages"]
    if len(values) != len(tiles) or len(bars) != len(pages):
        raise Refused(english('addon.errors.pages.fields'))
    holders = {tile["entity"]: i for i, tile in enumerate(tiles) if not is_key(tile) and not tile.get("bar")}
    initial_tiles = [tile_message(value, tile, initial=True, holders=holders) for value, tile in zip(values, tiles)]
    sums = sums or []
    initial_bars = [page_message(page, i, bar, initial=True, sections=sections, sums=sums[i] if i < len(sums) else None,
                                 home=page["id"] == record["layout"]["homePageId"])
                    for i, (page, bar) in enumerate(zip(pages, bars))]
    # An automatic icon is a nicety: a page so full that only its icon makes the message too long goes without.
    for message in initial_bars:
        if "dock_icon" in message and not fits({**message, "v": PROTOCOL, "session": "0" * 16, "seq": 0xFFFFFFFF, "rev": revision}):
            del message["dock_icon"]
    live_values = [tile_message(value, tile, initial=False) for value, tile in zip(values, tiles)]
    begin = {"op": "begin", "inbox": inbox, "title": record["layout"]["title"], "pages": len(pages),
             "tiles": len(tiles), "home": next(i for i, p in enumerate(pages) if p["id"] == record["layout"]["homePageId"]), **region}
    for message in [begin, *initial_tiles, *initial_bars, *live_values]:
        bounded({**message, "v": PROTOCOL, "session": "0" * 16, "seq": 0xFFFFFFFF, "rev": revision})
    return begin, initial_tiles, initial_bars, live_values


# own_camera: a tile of the screen's own camera is drawn on the screen from the camera itself (plugin API 0.22,
# firmware live_view.h is_own), so the app answers such a tile "own:" (picture_service, Manager.own_camera_of).
CAP_FLAGS = ("live", "speaker", "microphone", "echo_cancel", "camera", "own_camera")
CAP_COUNTS = ("live_tiles", "psram_kb", "internal_kb", "text_tiles", "text_bytes", "todo_items")
# picture_turn: the screen's glass is turned (LVGL's rotation: 90, 180 or 270 degrees) and it takes its live pictures
# turned so, to copy them onto the glass straight (live_pictures.TURNS); 0 for one that is not, or does not say.
PICTURE_TURNS = (90, 180, 270)


# The features a screen can gain or lose while it runs, read at every ping too (PageSender.now): the sounds it plays as
# files and whether its speaker is a buzzer, which a second chip that has to answer decides (firmware hw::speaker_now).
LIVE_FEATURES = ("sounds", "buzzer")


def steps_of(answer):
    """The board's own steps a screen sees done (docs/BOARD_STEPS.md), from its hello or a ping: {step: what it found},
    as the firmware of a second chip that answers. None for a screen that says nothing of steps: its firmware is from
    before its board had any, so it cannot tell whether one is done."""
    steps = answer.get("steps") if isinstance(answer, dict) else None
    if not isinstance(steps, dict):
        return None
    return {key: value for key, value in steps.items() if isinstance(key, str) and isinstance(value, str) and len(key) <= 40 and len(value) <= 40}


def caps_of(answer):
    """The capability record of a hello (firmware hw.h, docs/PLATFORM_PLAN.md 3.3): the flags of CAP_FLAGS as booleans and
    the counts of CAP_COUNTS as ints, or None for a count the screen did not give. A firmware without the record (before
    it existed) gets `live` from its features, and False for every other flag: an older screen is taken for what its
    features say, never for more."""
    answer = answer if isinstance(answer, dict) else {}
    record = answer.get("caps")
    record = record if isinstance(record, dict) else {}
    features = answer.get("features")
    features = {name for name in features if isinstance(name, str)} if isinstance(features, list) else set()
    caps = {flag: record.get(flag) is True for flag in CAP_FLAGS}
    if "live" not in record:
        caps["live"] = "live" in features
    for count in CAP_COUNTS:
        value = record.get(count)
        caps[count] = value if isinstance(value, int) and not isinstance(value, bool) and value >= 0 else None
    turn = record.get("picture_turn")
    caps["picture_turn"] = turn if turn in PICTURE_TURNS and not isinstance(turn, bool) else 0
    return caps


def caps_line(caps):
    """The record in one line for the log, one per screen whenever it changes (a hello after an update): "live, 4 live
    tiles, speaker, microphone, camera, no echo cancellation, 28272 KB PSRAM, 519 KB internal RAM"."""
    words = []
    for flag, name in (("live", "live"), ("speaker", "speaker"), ("microphone", "microphone"), ("camera", "camera"),
                       ("echo_cancel", "echo cancellation")):
        if flag == "echo_cancel":
            words.append(name if caps.get(flag) else "no " + name)
        elif caps.get(flag):
            words.append(name)
            if flag == "live" and caps.get("live_tiles") is not None:
                words.append(f"{caps['live_tiles']} live tiles")
    for count, unit in (("psram_kb", "KB PSRAM"), ("internal_kb", "KB internal RAM")):
        if caps.get(count) is not None:
            words.append(f"{caps[count]} {unit}")
    if caps.get("picture_turn"):
        words.append(f"live pictures turned {caps['picture_turn']}")
    return ", ".join(words)


def plugins_of(answer):
    """The plugin API and plugins of a hello (docs/PLUGINS.md): ("0.4", [{"id", "version", "tiles"}]), or (None, [])."""
    api = answer.get("plugin_api") if isinstance(answer, dict) else None
    if not isinstance(api, str) or not re.fullmatch(r"\d+\.\d+", api):
        return None, []
    plugins = []
    for item in answer.get("plugins") or []:
        if not isinstance(item, dict) or not isinstance(item.get("id"), str) or not re.fullmatch(r"[a-z][a-z0-9_]{0,31}", item["id"]):
            continue
        tiles = [tile for tile in item.get("tiles") or [] if isinstance(tile, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,31}", tile)]
        version = item.get("version") if isinstance(item.get("version"), str) else ""
        # Its screensavers (plugin API 0.14): a face of a step, or a step of its own, by their ids.
        savers = [saver for saver in item.get("savers") or [] if isinstance(saver, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,31}", saver)]
        plugins.append({"id": item["id"], "version": version[:16], "tiles": tiles[:8], "savers": savers[:4]})
        if len(plugins) == 16:
            break
    return api, plugins


GRID_WAYS = ("landscape", "portrait")


def grids_of(answer):
    """The grids a screen takes, each way its glass hangs, the one it keeps for each, and which way it hangs now (firmware
    0.53.0+): {"upright": bool, "landscape": {"columns", "rows", "min": [c, r], "max": [c, r]}, "portrait": {...}}. None
    for a screen that says nothing: its grid is the one it was built with, and no other can be sent to it."""
    grids = answer.get("grids") if isinstance(answer, dict) else None
    if not isinstance(grids, dict) or type(grids.get("upright")) is not bool:
        return None
    digit = lambda n: type(n) is int and 1 <= n <= 9  # noqa: E731 (a size goes as "CxR", one digit each)
    out = {"upright": grids["upright"]}
    for way in GRID_WAYS:
        grid = grids.get(way)
        if not isinstance(grid, dict):
            return None
        least, most = grid.get("min"), grid.get("max")
        if not all(isinstance(pair, list) and len(pair) == 2 and all(digit(n) for n in pair) for pair in (least, most)):
            return None
        if not (digit(grid.get("columns")) and digit(grid.get("rows")) and least[0] <= grid["columns"] <= most[0]
                and least[1] <= grid["rows"] <= most[1]):
            return None
        out[way] = {"columns": grid["columns"], "rows": grid["rows"], "min": list(least), "max": list(most)}
    return out


def grid_takes(grids, way, columns, rows):
    """Whether a screen's grids (grids_of) take columns x rows the way named ("landscape" or "portrait")."""
    if not grids or way not in GRID_WAYS:
        return False
    least, most = grids[way]["min"], grids[way]["max"]
    return least[0] <= columns <= most[0] and least[1] <= rows <= most[1]


def ceiling_of(value, most):
    """A ceiling from a hello (firmware 0.34.0+): a whole number from 1 to `most`, or None for anything else."""
    return value if type(value) is int and 1 <= value <= most else None

def memory_of(answer):
    """The memory figures of a hello or ping reply (firmware 0.34.0+, components/smart_display/tile_memory.h), in bytes:
    the room for tiles and what the tiles on the screen take, what the tile catalogue's prices need from the board to
    price a tile (whether it has PSRAM, the size of a tile and of its block of extras: core.tile_cost), and whether a tile
    went without its extras for want of memory lately. None when the screen says nothing. `room` is None while the screen
    is still measuring (firmware 0.51.0): it samples its room only once a layout has settled, and says no room before."""
    memory = answer.get("memory") if isinstance(answer, dict) else None
    if not isinstance(memory, dict): return None
    room, used, tile, extra, page = (memory.get(key) for key in ("room", "used", "tile", "extra", "page"))
    fits = lambda value: type(value) is int and 0 <= value < 1 << 24
    if not all(fits(value) for value in (used, tile, extra, page)) or not tile or not extra:
        return None
    if "room" in memory and not fits(room):
        return None
    if type(memory.get("psram")) is not bool: return None
    return {"room": room, "used": used, "psram": memory["psram"], "tile": tile, "extra": extra, "page": page,
            "short": memory.get("short") == 1}


class Sender:
    """All layout, value, history, option and image messages share this lock.

    send(message) must return the response to that particular API call. It must
    not substitute HA's cached text-entity state. alive() checks that the saved
    configuration being sent is still current after each asynchronous step.
    """

    def __init__(self, send, name=None):
        self.send = send
        self.name = name  # the screen's, for the log
        self.lock = asyncio.Lock()
        self.session = None
        self.sequence = 0
        self.revision = None
        self.confirmed = None
        self.failed_revision = None
        self.failure = None
        self.values, self.bars, self.sums = [], [], []
        # The revision whose live values (`values`) the screen acknowledged and still holds after an answer that did not
        # come, or None: the next delivery then sends only what it lacks (docs/PAGES.md, "An answer that does not come").
        self.held = None
        self.phase = "waiting"
        self.protocol = None
        self.tile_sizes = {"single", "wide", "full"}
        self.last_protocol = None
        self.last_tile_sizes = set(self.tile_sizes)
        self.bar_values = False
        self.appearance_updates = False
        self.group_lamps = False
        self.tile_keys = False
        self.tile_repeats = False
        self.free_pages = False
        self.features = set()
        # The board's own steps the screen sees done, {step: what it found} (steps_of), from its hello and every ping;
        # None until it said, and for a firmware that says nothing of steps.
        self.steps = None
        # Told the `storage` record of every hello and ping (docs/STORAGE.md): what is in the screen's slot, None for a
        # firmware that says nothing of one. Set by the manager.
        self.on_storage = None
        # The lock (docs/LOCK.md): what makes the op `lock` for this screen, whom its hello tells whether it has a code,
        # and what it was last told in this session. Set by the manager.
        self.lock_message, self.on_lock_code, self.lock_told = None, None, None
        # The features of its last hello, kept while it is offline (page_capabilities keeps them across restarts of the
        # app): what a save is judged by while the screen is away, so a template, to-do or call tile is not refused as
        # "needs newer firmware" only because the screen is off (GitHub #452). None until a hello named them.
        self.last_features = None
        # What its hardware can do (caps_of): nothing until its hello.
        self.caps = caps_of({})
        # The plugin API the firmware offers and the plugins built into it (docs/PLUGINS.md): None and [] for a firmware
        # without plugins, which refuses a plugin's tile.
        self.plugin_api, self.plugins = None, []
        # This screen's own ceilings and memory (firmware 0.34.0+): None while it has not said, and the last ones it said
        # for editing while it is offline (page_capabilities keeps them across restarts of the app).
        self.max_tiles = self.max_pages = self.max_bar_items = self.memory = None
        self.last_max_tiles = self.last_max_pages = self.last_max_bar_items = self.last_memory = None
        # The grids it takes and keeps (firmware 0.53.0+, grids_of): None while it has not said, and the last it said for
        # editing while it is offline (page_capabilities keeps them across restarts of the app).
        self.grids = self.last_grids = None
        self.structure, self.appearance = None, None

    def known_features(self):
        """The features of the screen as last heard: its hello's while it is connected, the last hello's while it is away,
        None when it never said (then no feature is held against a layout)."""
        return self.features if self.protocol is not None else self.last_features

    def timed_out(self):
        """An answer did not come: the session ends, but what the screen can do and the values it acknowledged stay. The
        next delivery opens with a hello, which says anew what it can do, and its begin says whether it still holds the
        layout."""
        self.session = self.confirmed = None
        self.phase = "waiting"

    def disconnected(self):
        self.held = None
        self.session = self.confirmed = self.protocol = None
        self.tile_sizes = {"single", "wide", "full"}
        self.bar_values = False
        self.appearance_updates = False
        self.group_lamps = False
        self.tile_keys = False
        self.tile_repeats = False
        self.free_pages = False
        self.features = set()
        self.caps = caps_of({})
        self.plugin_api, self.plugins = None, []
        self.max_tiles = self.max_pages = self.max_bar_items = self.memory = None
        self.grids = None
        self.structure, self.appearance = None, None
        self.phase = "waiting"
        self.failed_revision = self.failure = None

    async def _hello(self, empty=False):
        request = new_id()
        # `features`: what this app reads (docs/PICTURES.md): "pictures", every picture asked as one question
        # (picture_question). Older firmware reads only the request.
        hello = {"v": PROTOCOL, "op": "hello", "request": request, "features": ["pictures", "words_shade"]}
        # `empty`: this app has no tiles for the screen yet (app 0.4.74), so its starting screen asks for them instead of
        # waiting for Tessera (firmware 0.45.0). Older firmware reads only the request.
        if empty:
            hello["empty"] = True
        answer = await self.send(hello)
        if isinstance(answer, dict) and answer.get("protocol") == PROTOCOL:
            session = answer.get("session", "")
            if answer.get("request") != request or len(session) != 16 or any(c not in "0123456789abcdef" for c in session):
                raise DeliveryError("The screen returned an unrelated session")
            if answer.get("status") != "Session:" + session:
                raise DeliveryError("The screen did not grant a session")
            sizes = answer.get("tile_sizes", ["single", "wide", "full"])
            self.tile_sizes = {size for size in sizes if isinstance(size, str)} if isinstance(sizes, list) else {"single", "wide", "full"}
            self.protocol, self.session, self.sequence = PROTOCOL, session, 0
            self.last_protocol, self.last_tile_sizes = PROTOCOL, set(self.tile_sizes)
            self.bar_values = answer.get("bar_values") == 1
            self.appearance_updates = answer.get("appearance_updates") == 1
            self.group_lamps = answer.get("group_lamps") == 1
            # Tiles without a place, the keys of a bedside clock (firmware 0.8.0+).
            self.tile_keys = answer.get("tile_keys") == 1
            # One entity on several tiles (firmware 0.16.0+).
            self.tile_repeats = answer.get("tile_repeats") == 1
            # Eight pages on every grid (firmware 0.18.0+); before, as many as 64 tiles fill.
            self.free_pages = answer.get("free_pages") == 1
            # What else the screen takes, the list of its hello (firmware 0.19.0+): a newer option needs one name there
            # and none of its own here. climate_range: a thermostat's range on its -/+. The older flags above stay.
            listed = answer.get("features")
            self.features = {name for name in listed if isinstance(name, str)} if isinstance(listed, list) else set()
            self.last_features = set(self.features)
            # Its hardware's record (firmware hw.h): live video, speaker, microphone, echo cancellation, a camera of its
            # own, the live tiles it runs at once, its memory; from the features alone for an older firmware.
            caps = caps_of(answer)
            if caps != self.caps and "caps" in answer:
                LOG.info("%s: %s", self.name or "A screen", caps_line(caps))
            self.caps = caps
            # Plugins (docs/PLUGINS.md): the API it offers ("0.1") and what it runs, [{id, version, tiles}].
            self.plugin_api, self.plugins = plugins_of(answer)
            # Its own ceilings and the memory its tiles may take (firmware 0.34.0+): 64 tiles over eight pages when it says
            # nothing (core.Grid), and no memory check at all.
            self.max_tiles = ceiling_of(answer.get("max_tiles"), STORE_MAX_TILES)
            self.max_pages = ceiling_of(answer.get("max_pages"), STORE_MAX_PAGES)
            self.max_bar_items = ceiling_of(answer.get("max_bar_items"), STORE_MAX_BAR_ITEMS)
            self.last_max_tiles, self.last_max_pages, self.last_max_bar_items = self.max_tiles, self.max_pages, self.max_bar_items
            self.heard(answer)
            self.lock_told = None
            if self.on_lock_code and LOCK_FEATURE in self.features:
                self.on_lock_code(answer.get("lock_code") == 1)
            return PROTOCOL
        # This is an answer from the running old firmware, not cached registry metadata.
        if isinstance(answer, dict) and answer.get("protocol") in (None, 1) and answer.get("status") == "Error: protocol version":
            self.protocol, self.session = 1, None
            self.last_protocol, self.last_tile_sizes = 1, {"single", "wide", "full"}
            return 1
        raise DeliveryError("The running screen's protocol could not be verified")

    def heard(self, answer):
        """The memory figures and the grids of a hello or a ping, kept as the last ones too. Both come from the running
        firmware, so an answer without them means a firmware that keeps no budget or no choice of grid (a screen flashed
        back to an older release): the figures of the firmware before it go, as its ceilings do in the hello. While the
        screen is still measuring (no room yet, firmware 0.51.0) the last figures it measured stay the last ones."""
        self.memory = memory_of(answer)
        if self.memory is None or self.memory["room"] is not None:
            self.last_memory = self.memory
        self.grids = self.last_grids = grids_of(answer)
        self.now(answer)

    def now(self, answer):
        """What a screen can gain or lose while it runs, read from a hello and from every ping after it: whether its
        speaker works (a buzzer on a second chip that came or went, firmware hw::speaker_now) and with it the features
        of LIVE_FEATURES, and the board's own steps that it sees done (docs/BOARD_STEPS.md, the hello's `steps`).
        Everything else of a hello holds for its session."""
        if not isinstance(answer, dict):
            return
        listed = answer.get("features")
        if isinstance(listed, list):
            live = {name for name in listed if name in LIVE_FEATURES}
            self.features = (self.features - set(LIVE_FEATURES)) | live
            self.last_features = set(self.features)
        record = answer.get("caps")
        if isinstance(record, dict) and isinstance(self.caps, dict):
            self.caps["speaker"] = record.get("speaker") is True
        self.steps = steps_of(answer)
        if self.on_storage:
            self.on_storage(answer.get("storage"))

    async def probe(self, empty=False):
        async with self.lock:
            return await self._hello(empty)

    async def _tell_lock(self, revision):
        """What asks a code on this screen, when it was told something else in this session. The sender's lock is the
        caller's. It goes before a layout's `begin`, so a screen that did not take it gets no page that should be
        locked."""
        if not self.lock_message or LOCK_FEATURE not in self.features:
            return
        message = self.lock_message()
        if message != self.lock_told:
            await self._packet(message, revision, holds=False)
            self.lock_told = message

    async def lock_changed(self):
        """The same to a screen that holds its layout already."""
        async with self.lock:
            if self.session and self.confirmed:
                await self._tell_lock(self.confirmed)

    async def _packet(self, message, revision, *, holds=True):
        """`holds`: the screen answers with this revision. Before its `begin` it still names the layout of before."""
        if not self.session:
            raise DeliveryError("No verified screen session")
        self.sequence += 1
        if self.sequence > 0xFFFFFFFF:
            raise DeliveryError("A fresh screen session is required")
        packet = bounded({**message, "v": PROTOCOL, "session": self.session, "seq": self.sequence, "rev": revision})
        try:
            answer = await self.send(packet)
        except TimeoutError:
            # Once more, the same packet to the byte: a screen that took it answers without doing it again
            # (page_protocol::Packet::duplicate), and one that never got it takes it now. A screen that is gone fails on
            # its hello, which is never sent twice.
            LOG.info("%s did not answer %s in time; sent once more", self.name or "A screen", message["op"])
            answer = await self.send(packet)
        if not isinstance(answer, dict) or any(answer.get(k) != v for k, v in
                (("protocol", PROTOCOL), ("session", self.session), ("seq", self.sequence), *([("rev", revision)] if holds else []))):
            # Rejected packets do not advance the device's sequence. Preserve its
            # useful refusal, but never treat a stale success as acknowledgment.
            status = answer.get("status", "") if isinstance(answer, dict) else ""
            if status.startswith("Error: insufficient") or status.startswith("Error: invalid") or status.startswith("Error: incomplete"):
                raise Refused(english('addon.errors.pages.memory' if status.startswith('Error: insufficient') else 'addon.errors.pages.fields'))
            raise DeliveryError(status or "No matching screen acknowledgment")
        if answer.get("status") not in ("Synced", "Loading tiles"):
            raise DeliveryError(answer.get("status") or "Screen requested synchronization")
        return answer

    async def _value(self, index, message, revision):
        """One tile's value to the screen, when it has another one. The lock is the caller's."""
        if message == self.values[index]:
            return False
        short = SHORT_VALUES_FEATURE in (self.features)
        packet = (short_value(message, self.values[index]) if short else None) or message
        # Unknown until its answer: lost, or on the screen with only the answer lost.
        self.values[index] = None
        await self._packet(packet, revision)
        self.values[index] = deepcopy(message)
        return True

    async def hurry(self, index, tile, value, revision):
        """A value that waits for no round (Manager.alarm_now), to a screen that holds this layout. `value` makes it, at
        the moment it goes. A round that runs sends it itself between two of its messages (synchronize, `urgent`)."""
        came = time.monotonic()
        async with self.lock:
            if not self.session or self.confirmed != revision or index >= len(self.values):
                return None
            mine = time.monotonic()
            try:
                message = tile_message(await value(), tile, initial=False)
                made = time.monotonic()
                # Where its time went, in milliseconds: its turn, making it, the screen's answer. None: it had it already.
                return (round((mine - came) * 1000), round((made - mine) * 1000),
                        round((time.monotonic() - made) * 1000)) if await self._value(index, message, revision) else None
            except TimeoutError:
                self.timed_out()
                raise
            except (Exception, asyncio.CancelledError):
                self.disconnected()
                raise

    async def synchronize(self, inbox, record, region, values, bars, alive=lambda: True, bar=(), sums=None, alarms=None, urgent=None):
        """The document on the screen, and its revision. The arguments are Delivery's.

        Every message is size-checked before begin. Optional histories/images
        may arrive later; tile configuration and an initial HA value may not.
        """
        delivery = Delivery(self, inbox, record, region, values, bars, alive, bar, sums, alarms, urgent)
        if self.failed_revision == delivery.revision:
            raise Refused(self.failure)
        try:
            delivery.prepare()
        except Refused as error:
            # No begin was sent, so an already applied document remains valid.
            # Resolved live values may shrink again without a layout edit.
            self.failure, self.phase = error.message, "refused"
            raise
        async with self.lock:
            try:
                return await delivery.send()
            except Refused as error:
                self.failed_revision, self.failure = delivery.revision, error.message
                self.forget("refused")
                raise
            except TimeoutError:
                self.timed_out()
                raise
            except (Exception, asyncio.CancelledError):
                self.forget("waiting")
                raise

    def forget(self, phase):
        """What the screen holds is not known any more; what it can do still is."""
        self.held = None
        self.session = self.confirmed = None
        self.phase = phase

    async def ping(self):
        async with self.lock:
            if not self.confirmed: return False
            try:
                answer = await self._packet({"op": "ping"}, self.confirmed)
                if not answer.get("applied"): raise DeliveryError("Screen needs synchronization")
                self.heard(answer)
                return True
            except TimeoutError:
                self.timed_out()
                raise
            except (Exception, asyncio.CancelledError):
                self.disconnected()
                raise

    async def auxiliary(self, message, *, session, revision):
        """Drop a response if the request's view/configuration was superseded."""
        async with self.lock:
            if not self.session or self.session != session or self.confirmed != revision: return False
            message = {k: v for k, v in message.items() if k not in ("v", "session", "seq", "rev")}
            await self._packet(message, revision)
            return True


class Delivery:
    """One round of a document to one screen: its paint alone when that is all that changed, else the whole layout, and
    after it every value the screen has not acknowledged.

    values and bars are resolved snapshots for this validated document, `bar` the tiles of the top bar the values end
    with (prepare), `sums` the summaries of its sections and `alarms` what configuration() says of them. `alive()`: this
    is still the document to send. `urgent` ({index: (tile, makes its value)}: an alarm's tiles): first, and again after
    every message, each time as it is at that moment. What this round worked out earlier may be behind by now."""

    def __init__(self, sender, inbox, record, region, values, bars, alive, bar, sums, alarms, urgent):
        self.sender, self.inbox, self.record, self.region = sender, inbox, record, region
        self.values, self.bars, self.bar, self.given_sums = values, bars, bar, sums or []
        self.alive, self.alarms, self.urgent = alive, alarms, urgent or {}
        self.pages = record["layout"]["pages"]
        self.with_sections(sections_drawn(sender.features))

    def with_sections(self, sections):
        self.sections = sections
        self.sums = self.given_sums if sections else []
        self.revision = configuration(self.record, self.region, self.bar, sections, self.alarms)

    def prepare(self):
        self.begin, self.initial_tiles, self.initial_bars, self.live_values = prepare(
            self.inbox, self.record, self.region, self.values, self.bars, self.bar, self.sections, self.sums, self.alarms)

    def current(self):
        if not self.alive():
            raise Superseded("A newer saved layout is waiting")

    async def packet(self, message):
        answer = await self.sender._packet(message, self.revision)
        self.current()
        return answer

    async def send(self):
        sender = self.sender
        self.current()
        structure, appearance = sender.structure, sender.appearance
        if sender.confirmed != self.revision or not sender.session:
            structure, appearance = appearance_configuration(self.record, self.region, self.initial_tiles, bar=self.bar,
                                                             sections=self.sections, alarms=self.alarms)
            if not (sender.session and sender.confirmed and sender.appearance_updates and structure == sender.structure
                    and await self.repaint(appearance)):
                await self.send_layout()
        await self.send_values()
        await self.send_bars()
        sender.confirmed, sender.phase = self.revision, "applied"
        sender.structure, sender.appearance = structure, appearance
        sender.failed_revision = sender.failure = None
        return self.revision

    async def repaint(self, appearance):
        """The names and backgrounds that changed on a screen that has the rest already; False when that is too much for
        one message, and the whole layout goes."""
        sender = self.sender
        changed = lambda part: [item for item, old in zip(appearance[part], sender.appearance[part]) if item != old]
        update = {'op': 'appearance', 'base': sender.confirmed, 'title': appearance['title'],
                  'pages': changed('pages'), 'tiles': changed('tiles')}
        try:
            bounded({**update, 'v': PROTOCOL, 'session': sender.session, 'seq': 0xFFFFFFFF, 'rev': self.revision})
        except Refused:
            return False
        answer = await self.packet(update)
        if not answer.get('applied'):
            raise DeliveryError('The appearance update was not activated')
        sender.revision = self.revision
        return True

    # ----- The whole layout

    async def send_layout(self):
        sender = self.sender
        sender.phase = "applying"
        if await sender._hello() != PROTOCOL:
            raise Refused(english('editor.pages.update_notice'))
        self.follow_hello()
        self.check_features()
        self.check_ceilings()
        self.choose_grid()
        self.current()
        answer = await self.transaction()
        # What the screen keeps now: the grid it was just given (every answer says its grids; the memory
        # figures only a hello's or a ping's, so this is not heard()).
        if grids_of(answer) is not None:
            sender.grids = sender.last_grids = grids_of(answer)
        # The page messages just sent carry the summaries as they are now.
        sender.bars, sender.sums = [], deepcopy(self.sums)
        sender.held = self.revision

    def follow_hello(self):
        """Sections (docs/PAGES.md "Sections") as this hello says: a screen first heard now, or flashed to firmware with or
        without them, gets its pages' messages with or without them in this same round."""
        sections = sections_drawn(self.sender.features)
        if sections != self.sections and any(sections_of(page) for page in self.pages):
            self.with_sections(sections)
            self.prepare()

    def check_features(self):
        """Refuse what this firmware does not draw."""
        sender, tiles = self.sender, self.initial_tiles
        firmware_first = lambda version: Refused(english('addon.errors.layout.firmware_first', version='.'.join(map(str, version))))
        # Tiles of the top bar only to a screen that still names them: one flashed back to an older firmware
        # gets the layout without them on the next round, which its hello now decides.
        if self.bar and BAR_CARDS_FEATURE not in sender.features:
            raise Superseded("The screen takes no tiles of the top bar")
        # A screen that takes the layout's grid (firmware 0.53.0+) takes that grid's sizes; its hello names
        # those of the grid it is on.
        sizes = sizes_on(grid_of_record(self.record)) if sender.grids is not None else sender.tile_sizes
        if any(message["o"].get("size", "single") not in sizes for message in tiles):
            raise Refused(english('addon.errors.pages.update_tall'))
        if not sender.tile_keys and any("in" in message for message in tiles):
            raise firmware_first(NIGHTSTAND_MIN_FIRMWARE)
        if not sender.tile_repeats and repeated_entities(tiles):
            raise firmware_first(ENTITY_REPEAT_MIN_FIRMWARE)
        # A plugin's tile goes only to a screen that offers the plugin API; one without the plugin itself draws
        # it as a plain card that says so (plugin_host.h), which is never an error.
        if "plugins" not in sender.features and any(message.get("entity", "").startswith("plugin:") for message in tiles):
            raise Refused(english('addon.errors.plugins.firmware'))
        if not sender.free_pages and self.begin["pages"] > grid_of_record(self.record).legacy_pages:
            raise firmware_first(FREE_PAGES_MIN_FIRMWARE)

    def check_ceilings(self):
        """Past this screen's own ceilings (64 and eight when it says none): refused here, before a begin the screen would
        refuse with nothing more than "invalid layout"."""
        most_tiles = self.sender.max_tiles or FIRMWARE_MAX_TILES
        if self.begin["tiles"] > most_tiles:
            raise Refused(english('addon.errors.layout.tiles_max', n=most_tiles))
        if self.begin["pages"] > (self.sender.max_pages or FIRMWARE_MAX_PAGES):
            raise Refused(english('addon.errors.pages.pages_full'))
        if any(len(items) > self.most_bar_items for items in self.bars):
            raise Refused(english('addon.errors.top_bar.full', n=self.most_bar_items))

    @property
    def most_bar_items(self):
        return self.sender.max_bar_items or FIRMWARE_MAX_BAR_ITEMS

    def choose_grid(self):
        """The grid the layout is counted on, to a screen that takes another (firmware 0.53.0+): it changes to it under its
        loading screen before the tiles come. One its glass does not take is the editor's to fix."""
        grids = self.sender.grids
        if grids is None:
            return
        source = self.record["sourceGrid"]
        # The way it is to hang (region "upright", app 0.4.85), else the way it hangs now.
        way = "portrait" if self.region.get("upright", grids["upright"]) else "landscape"
        if not grid_takes(grids, way, source["columns"], source["rows"]):
            raise Refused(english('addon.errors.pages.grid_range'))
        self.begin = {**self.begin, "grid": [source["columns"], source["rows"]]}

    async def transaction(self):
        """begin, every page and tile, commit; begin alone when the screen says it still has this revision. What is locked
        goes first of all."""
        sender = self.sender
        await sender._tell_lock(self.revision)
        answer = await sender._packet(self.begin, self.revision)
        sender.revision = self.revision
        self.current()
        resumed = bool(answer.get("applied"))
        if not resumed:
            sender.held = None
            for message in [*self.initial_bars, *self.initial_tiles]:
                await self.packet(message)
            answer = await self.packet({"op": "commit"})
        if not answer.get("applied"):
            raise DeliveryError("The complete page configuration was not activated")
        # A resumed active revision still needs the latest values: all of them, or after an answer that did
        # not come those the screen did not acknowledge. A screen that restarted holds no layout, so its
        # begin is never a resumed one.
        if not (resumed and sender.held == self.revision):
            sender.values = []
        return answer

    # ----- What changes on it

    async def send_values(self):
        """The layout is on the screen: from here on each value counts as held once it is acknowledged."""
        sender, values = self.sender, self.live_values
        sender.held = self.revision
        sender.values = [*sender.values[:len(values)], *[None] * (len(values) - len(sender.values))]
        await self.alarms_first()
        for i, message in enumerate(values):
            if i not in self.urgent and await sender._value(i, message, self.revision):
                self.current()
                await self.alarms_first()

    async def alarms_first(self):
        for i, (tile, value) in self.urgent.items():
            await self.sender._value(i, tile_message(await value(), tile, initial=False), self.revision)

    async def send_bars(self):
        """The top bars that changed, and the summaries of the sections."""
        sender = self.sender
        bars = bar_value_messages(self.bars, sender.bars, self.most_bar_items) if sender.bar_values else [
            page_message(page, i, items, initial=False) for i, (page, items) in enumerate(zip(self.pages, self.bars))
            if i >= len(sender.bars) or items != sender.bars[i]]
        for message in [*bars, *sums_messages(self.pages, self.sums, sender.sums, self.sections)]:
            await self.packet(message)
        sender.sums, sender.bars = deepcopy(self.sums), deepcopy(self.bars)
