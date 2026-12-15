"""Where a robot vacuum is on its map while it cleans, sent to the screens that draw it there (docs/VACUUM.md, "The robot
on its map").

The map Home Assistant hands out is a picture that an integration makes new now and then: a Roborock S8's came 42 seconds
after it began and then after 53 more (2026-12-15), so a robot drawn in it jumps across the room once a minute. Some
integrations say where the robot is when they are asked. Then the screen gets the map without a robot on it
(vacuum_map.Drawing.bare) and the robot's place beside it, every few seconds, and draws the robot itself, with the lane it
leaves (components/smart_display/map_robot.h).

A place comes in the robot's own measure (ROBOTS: millimetres on Roborock's map, up where the picture has down), so it
has to be laid on the picture once. The picture says where: the robot is drawn in it. A place asked while the robot stands
where the last picture drew it gives the difference of the two, which holds for every other place on that map (`Fix`).
A pair taken at rest is exact; until there is one, the pairs of a run do, each a second or two late. What most pairs agree
on counts, and it is kept (DATA), so an app that starts halfway a run goes on.

A robot is asked only while it drives and a screen shows its map: one question in PACE seconds, and nothing at rest.

What it knows: places, pictures of maps and which screens show them. What it does not: how a screen is reached or what a
tile says (server.Manager hands both in). tests/test_vacuum_live.py proves it.
"""
import asyncio
import logging
import statistics
import time

import atomic

LOG = logging.getLogger('screen_manager')
# The hello flag of a screen that draws the robot over its map itself (op "robot").
FEATURE = 'vacuum_live'
# The faces of a vacuum's tile that show its map.
FACES = ('map', 'map_rooms')
DRIVES = ('cleaning', 'returning')
# Per integration: the action that answers with the robot's place, and how many of its measure go into one cell of the
# map's grid (Roborock: 50 mm a cell, x to the right, y up).
ROBOTS = {'roborock': ('roborock', 'get_vacuum_current_position', 50.0)}
PACE = 3.0             # from one question to the next; an answer took about one second
AGAIN = 6.0            # after a question without an answer (Roborock has none for the first twenty seconds of a run)
ANSWER_SECONDS = 15
PAIRS = 9              # the last pairs of a map that are kept
AGREE_CELLS = 14       # pairs this close to each other say the same: 70 cm, as far as a robot drives in two seconds
FAR_CELLS = 60         # a run's pair this far off what was known (3 m) does not belong to it
FORGET_SECONDS = 1800  # a screen that was sent nothing of a robot for this long no longer shows it
DATA = 'vacuum_live.json'


class Fix:
    """Where the robot's measure lies on one map's picture: the differences found so far, each [x, y] in cells of the
    grid, and the one most of them agree on. `exact`: they were taken while the robot stood."""

    def __init__(self, size, pairs=(), exact=False):
        self.size, self.pairs, self.exact, self.doubts = tuple(size), [tuple(pair) for pair in pairs][-PAIRS:], bool(exact), 0

    def add(self, drawn, place, per_cell, stands):
        """The robot is drawn at `drawn` (cells of the whole picture) and says it is at `place` (its own measure).
        Whether this changed what is known."""
        pair, before = (drawn[0] - place[0] / per_cell, drawn[1] + place[1] / per_cell), self.offset()
        if self.exact and not stands:
            # A run only checks what a robot at rest said: far off twice, and the map lies elsewhere now.
            far = max(abs(pair[0] - before[0]), abs(pair[1] - before[1])) > FAR_CELLS
            self.doubts = self.doubts + 1 if far else 0
            if self.doubts < 2:
                return False
            self.pairs, self.exact, self.doubts = [], False, 0
        elif stands and not self.exact:
            self.pairs, self.exact = [], True
        self.pairs = [*self.pairs, pair][-PAIRS:]
        return self.offset() != before

    def offset(self):
        if not self.pairs:
            return None
        near = lambda pair: [other for other in self.pairs if abs(other[0] - pair[0]) <= AGREE_CELLS and abs(other[1] - pair[1]) <= AGREE_CELLS]
        # The newest wins between groups as large as each other: a map that was made anew lies elsewhere.
        best = max(enumerate(self.pairs), key=lambda item: (len(near(item[1])), item[0]))[1]
        group = near(best)
        return statistics.median(x for x, _ in group), statistics.median(y for _, y in group)

    def cell(self, place, per_cell):
        """The cell of the whole picture a place lies on, or None while nothing is known."""
        offset = self.offset()
        return None if offset is None else (offset[0] + place[0] / per_cell, offset[1] - place[1] / per_cell)


class Robots:
    """`ask(domain, service, entity)`: the action's answer for a robot (a coroutine); `drawing(entity)`: (map entity, mark,
    vacuum_map.Drawing) of the map it has now, read if need be (a coroutine), or None; `state(entity)`, `platform(entity)`:
    what Home Assistant says; `push(inbox, message)`: a message to a screen (a coroutine), whether it went."""

    def __init__(self, folder, ask, drawing, state, platform, push, clock=time.monotonic):
        self.path = folder / DATA if folder else None
        self.ask, self.drawing, self.state, self.platform, self.push, self.clock = ask, drawing, state, platform, push, clock
        kept = (atomic.read_json(self.path, 1) if self.path else None) or {}
        self.fixes = {key: Fix(value['size'], value['pairs'], value.get('exact')) for key, value in (kept.get('maps') or {}).items()
                      if isinstance(value, dict) and value.get('size') and isinstance(value.get('pairs'), list)}
        self.places = {}    # entity -> the robot's last place, in its own measure
        self.drawn = {}     # entity -> (map entity, Drawing) last seen
        self.watching = {}  # entity -> {inbox: when it was last sent something of it}
        self.runs = {}      # entity -> the task that follows it
        self.paired = {}    # entity -> the mark of the picture that gave the last pair

    def follows(self, entity):
        return self.platform(entity) in ROBOTS

    # ----- what a screen is told -----
    def at(self, entity):
        """[x, y, shape]: the place in ten-thousandths of the map as it is drawn, and the map's width to its height in
        thousandths; None while the place or the map is not known."""
        place, held = self.places.get(entity), self.drawn.get(entity)
        if not place or not held or not self.follows(entity):
            return None
        key, drawing = held
        fix = self.fixes.get(key)
        cell = fix.cell(place, ROBOTS[self.platform(entity)][2]) if fix and fix.size == drawing.canvas and drawing.flat else None
        if cell is None:
            return None
        x, y = (cell[0] - drawing.corner[0]) / drawing.w, (cell[1] - drawing.corner[1]) / drawing.h
        # Off the map: the pairs are wrong, or the map is another one. Better no robot than one in the neighbour's house.
        if not (-0.05 <= x <= 1.05 and -0.05 <= y <= 1.05):
            return None
        part = lambda v: int(round(min(1.0, max(0.0, v)) * 10000))
        return [part(x), part(y), int(round(drawing.w / drawing.h * 1000))]

    def shown(self, inbox, entity):
        """A screen's tile with this robot's map goes out now: what `at` says, and the robot is followed for it."""
        if not self.follows(entity):
            return None
        self.watching.setdefault(entity, {})[inbox] = self.clock()
        if self.state(entity) in DRIVES or self.at(entity) is None:
            self.start(entity)
        return self.at(entity)

    # ----- following it -----
    def start(self, entity):
        task = self.runs.get(entity)
        if task is not None and not task.done():
            return
        try:
            self.runs[entity] = asyncio.ensure_future(self.follow(entity))
        except RuntimeError:
            pass  # no loop: a test that only asks what a screen is told

    async def follow(self, entity):
        """Ask while it drives, and once more where it came to rest; at rest one answer is enough. A robot that does not
        answer at rest is left alone until its tile goes out again."""
        while True:
            began, drives = self.clock(), self.state(entity) in DRIVES
            if not self.wanted(entity):
                return
            found = await self.locate(entity)
            if found:
                await self.tell(entity)
            if not drives:
                return
            await asyncio.sleep(max(0.5, (PACE if found else AGAIN) - (self.clock() - began)))

    def wanted(self, entity):
        now = self.clock()
        screens = {inbox: at for inbox, at in self.watching.get(entity, {}).items() if now - at < FORGET_SECONDS}
        self.watching[entity] = screens
        return bool(screens)

    async def locate(self, entity):
        domain, service, per_cell = ROBOTS[self.platform(entity)]
        try:
            answer = await asyncio.wait_for(self.ask(domain, service, entity), ANSWER_SECONDS)
            place = (answer or {}).get(entity) or {}
            x, y = float(place['x']), float(place['y'])
        except Exception as error:  # noqa: BLE001 - a robot that does not say leaves the map with its own picture
            LOG.debug('%s does not say where it is (%s)', entity, type(error).__name__)
            return False
        self.places[entity] = (x, y)
        await self.pair(entity, per_cell)
        return True

    async def pair(self, entity, per_cell):
        """The place just heard beside the robot in the map's picture, once per picture."""
        held = await self.drawing(entity)
        if not held:
            return
        key, mark, drawing = held
        self.drawn[entity] = (key, drawing)
        if not drawing.flat or drawing.robot_at is None or self.paired.get(entity) == mark:
            return
        stands, first = self.state(entity) not in DRIVES, self.paired.get(entity) is None
        self.paired[entity] = mark
        if first and not stands:
            return  # a picture from before this app looked says where the robot was then
        fix = self.fixes.get(key)
        if fix is None or fix.size != drawing.canvas:
            fix = self.fixes[key] = Fix(drawing.canvas)
        if not fix.add(drawing.robot_at, self.places[entity], per_cell, stands):
            return
        LOG.info('%s is laid on its map (%d place%s%s)', entity, len(fix.pairs), '' if len(fix.pairs) == 1 else 's', '' if fix.exact else ', from a run')
        if self.path:
            try:
                atomic.write_json(self.path, {'version': 1, 'maps': {k: {'size': list(f.size), 'exact': f.exact, 'pairs': [list(p) for p in f.pairs]}
                                                                     for k, f in self.fixes.items()}})
            except OSError as error:
                LOG.warning('Where the robot lies on its map is not kept: %s', error)

    async def tell(self, entity):
        at = self.at(entity)
        if at is None:
            return
        for inbox in list(self.watching.get(entity, {})):
            try:
                await self.push(inbox, {'v': 2, 'op': 'robot', 'e': entity, 'at': at})
            except Exception as error:  # noqa: BLE001 - a screen that went away hears the next one
                LOG.debug('The robot did not reach %s (%s)', inbox, type(error).__name__)
