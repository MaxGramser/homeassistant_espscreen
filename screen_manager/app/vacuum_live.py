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
That difference is a whole number of cells (a robot's map begins on a cell of its own measure), so a pair taken at rest is
exact once it is rounded. A run finds it as well: Roborock draws the line of the run in its map, and there is one
difference with which the robot's last places all lie on it (`on_line`). Measured on a Roborock S8 (2026-12-15): 160
places of a run lay half a centimetre from that line, none more than one. Until then the last pairs of the run do,
each a second or two late. What is found is kept (DATA), so an app that starts halfway a run goes on.

The map of a Roborock comes through its maker's cloud, also when it is asked where it is, and that cloud takes so many
questions and no more: it says nothing, it only stops answering, and the library's maintainers tell people to stay away for days
then (python-roborock issue 318; Home Assistant itself waits 30 seconds between two maps for it). An evening of over a thousand
questions brought it on here (2026-12-15): three were answered, then none for half a minute, a new connection or not. So:
- it is asked only while it drives and somebody has its map before them: an awake screen with the map on its glass says so each
  twenty seconds (EVENT). One question in PACE seconds serves every screen;
- the more it was asked in the last day, the slower it is asked: FREE questions at PACE, then a gap that grows to SLOWEST
  by DAY questions and stays there (`gap`). Slower, never stopped: the screen drives the robot from one place to the next in
  the time between two, so a slower pace is a smoother, coarser line, not a robot that stands. A run of an hour that
  somebody watches throughout costs FREE; a day of runs before a screen costs some DAY and goes on at SLOWEST;
- when three of the last few get no answer, none is asked for QUIET seconds. Not in the first SETTLING seconds of a run: Roborock
  builds its map then, and a question waits out Home Assistant's ten seconds for it (three starts of four did so, 2026-12-16).
  As a run ends it does the same for a question or two, before its state says it goes home;
- and without questions its place is where the last picture of Home Assistant has it, once in half a minute or so, and the lane
  that comes with that picture is whole all the same.

A person may put a floor plan of their own under the robot (vacuum_picture.py). Then the place is told on that one, and for
a robot that does not say where it is, the place the integration's last picture drew it at.

What it knows: places, pictures of maps and which screens show them. What it does not: how a screen is reached or what a
tile says (manager/vacuums.py hands both in). tests/test_vacuum_live.py proves it.
"""
import asyncio
import logging
import statistics
import time

import atomic

LOG = logging.getLogger('screen_manager')
# The hello flag of a screen that draws the robot over its map itself (op "robot").
FEATURE = 'vacuum_live'
# What a screen fires while somebody has a robot's map before them.
EVENT = 'esphome.screen_robot'
DRIVES = ('cleaning', 'returning')
# Per integration: the action that answers with the robot's place, and how many of its measure go into one cell of the
# map's grid (Roborock: 50 mm a cell, x to the right, y up).
ROBOTS = {'roborock': ('roborock', 'get_vacuum_current_position', 50.0)}
LINES = {'roborock': (147, 194, 238)}  # the colour of the line of a run in its map
LANE_BYTES = 2400       # of a lane in one message (a screen takes 4096 in all)
LINE_PLACES, LINE_SHARE, LINE_NEXT, LINE_REACH = 12, 0.8, 0.8, 2  # on_line: places asked for, the share of them on the line, the
                                                                 # most another difference may have of the best, cells tried around
BODY = 350.0           # how wide a robot is, in that measure: 35 cm, and what it says is its middle
PACE = 5.0             # from one question to the next
FREE = 720             # questions in a day at PACE: an hour of looking. 500 in an hour were all answered (2026-12-16)
DAY = 1500             # by so many in a day the gap is SLOWEST
SLOWEST = 30.0         # the gap it grows to: as often as Home Assistant itself asks a Roborock for its map
LOST_OF, LOST = 5, 3   # of so many questions so many without an answer: the cloud had enough of us. Two come as a run ends,
                       # while Roborock makes its last map (three of nine ends on 2026-12-16), and are none
QUIET = 1800           # so long it is not asked then
SETTLING = 90          # the first seconds of a run, whose questions without an answer do not count for QUIET
RESTS = 6              # questions after a run until it says the same place twice
AGAIN = 6.0            # after a question without an answer (Roborock has none for the first twenty seconds of a run)
ANSWER_SECONDS = 15    # Home Assistant gives up after ten
REST = 0.4             # at least this long between an answer and the next question
PAIRS = 9              # the last pairs of a map that are kept
AGREE_CELLS = 14       # pairs this close to each other say the same: 70 cm, as far as a robot drives in two seconds
FAR_CELLS = 60         # a run's pair this far off what was known (3 m) does not belong to it
TRAIL_SECONDS = 180    # its last places: they are laid on the line of the run
MOVED_SECONDS = 60     # a robot that was elsewhere this short ago does not stand yet
LOOK_SECONDS = 50      # somebody looked: good for this long (a screen says it each 20 s)
DATA = 'vacuum_live.json'


class Fix:
    """Where the robot's measure lies on one map's picture: the differences found so far, each [x, y] in cells of the
    grid, and the one most of them agree on. `exact`: they were taken while the robot stood. `size`: the sheet they
    hold on (vacuum_map.Drawing.sheet); on another one they say nothing."""

    def __init__(self, size, pairs=(), exact=False):
        self.size, self.pairs, self.exact, self.doubts = tuple(size), [tuple(pair) for pair in pairs][-PAIRS:], bool(exact), 0

    def add(self, drawn, place, per_cell, stands):
        """The robot is drawn at `drawn` (cells of the whole picture) and says it is at `place` (its own measure).
        Whether this changed what is known."""
        pair, before = (drawn[0] - place[0] / per_cell, drawn[1] + place[1] / per_cell), self.offset()
        was = self.exact
        if self.exact and not stands:
            # A run only checks what a robot at rest said: far off twice, and the map lies elsewhere now.
            far = max(abs(pair[0] - before[0]), abs(pair[1] - before[1])) > FAR_CELLS
            self.doubts = self.doubts + 1 if far else 0
            if self.doubts < 2:
                return False
            self.pairs, self.exact, self.doubts = [], False, 0
        elif stands and self.exact:
            # The picture may be from before it came to rest (Home Assistant makes no new one once a run is over), so a pair
            # at rest never moves what is exact: the line of the next run does, when it must.
            return False
        elif stands:
            self.pairs, self.exact = [], True
        self.pairs = [*self.pairs, pair][-PAIRS:]
        return self.offset() != before or self.exact != was  # exact on the same spot is news too: it is kept

    def offset(self):
        if not self.pairs:
            return None
        near = lambda pair: [other for other in self.pairs if abs(other[0] - pair[0]) <= AGREE_CELLS and abs(other[1] - pair[1]) <= AGREE_CELLS]
        # The newest wins between groups as large as each other: a map that was made anew lies elsewhere.
        best = max(enumerate(self.pairs), key=lambda item: (len(near(item[1])), item[0]))[1]
        group = near(best)
        found = statistics.median(x for x, _ in group), statistics.median(y for _, y in group)
        return (round(found[0]), round(found[1])) if self.exact else found

    def settle(self, offset):
        """Found for certain. Whether that is news: a cell beside what is exact is only how a picture was rounded."""
        if self.exact and max(abs(a - b) for a, b in zip(self.offset(), offset)) <= 1:
            return False
        self.pairs, self.exact, self.doubts = [tuple(offset)], True, 0
        return True

    def cell(self, place, per_cell):
        """The cell of the whole picture a place lies on, or None while nothing is known."""
        offset = self.offset()
        return None if offset is None else (offset[0] + place[0] / per_cell, offset[1] - place[1] / per_cell)


def on_line(drawing, places, per_cell, colour, held=None):
    """The whole difference [x, y] with which the places lie on the line of the run in the map, or None while they do on
    more than one: a robot that only drove straight on may have done so anywhere along that line. `held`: the exact one
    there is, which stays as long as the places lie on the line with it (a map full of lanes has a line nearly everywhere)."""
    g, (left, top), full = drawing.g, drawing.corner, drawing.full
    (wide, high), seen, spots = full.size, set(), []
    for x, y in places:
        cell = (round(x / per_cell), round(y / per_cell))
        if cell not in seen:
            seen.add(cell)
            spots.append((x / per_cell, y / per_cell))
    if len(spots) < LINE_PLACES or drawing.robot_at is None:
        return None
    places = spots

    line = drawing.line(colour)  # a pixel wider on every side
    spots = [(round((x - left) * g), round((-y - top) * g)) for x, y in spots]

    def fits(cell):
        dx, dy = cell[0] * g, cell[1] * g
        return sum(0 <= x + dx < wide and 0 <= y + dy < high and line[(y + dy) * wide + x + dx] for x, y in spots)
    reach = range(-LINE_REACH, LINE_REACH + 1)
    # Near one of the places the robot of the picture stood: those are the differences worth trying.
    tried = {(round(drawing.robot_at[0] - x) + i, round(drawing.robot_at[1] + y) + k) for x, y in places for i in reach for k in reach}
    if held and fits(held) >= LINE_SHARE * len(spots):
        return None
    score = {cell: fits(cell) for cell in tried}
    best = max(score, key=score.get)
    others = max((n for cell, n in score.items() if max(abs(cell[0] - best[0]), abs(cell[1] - best[1])) > 1), default=0)
    return best if score[best] >= LINE_SHARE * len(spots) and others <= LINE_NEXT * score[best] else None


def written(cells):
    """Numbers in rising order as text: by turns how many are skipped and how many are there, five bits a character (the
    sixth: more follows). components/smart_display/vacuum_live.h reads it."""
    out, spans, at = [], [], 0
    for cell in sorted(cells):
        if spans and cell == spans[-1][0] + spans[-1][1]:
            spans[-1][1] += 1
        else:
            spans.append([cell, 1])
    for start, length in spans:
        for value in (start - at, length):
            while value >= 32:
                out.append(chr(63 + (value & 31 | 32)))
                value >>= 5
            out.append(chr(63 + value))
        at = start + length
    return ''.join(out)


class Robots:
    """`ask(domain, service, entity)`: the action's answer for a robot (a coroutine); `drawing(entity)`: (map entity, mark,
    vacuum_map.Drawing) of the map it has now, read if need be (a coroutine), or None; `state(entity)`, `platform(entity)`:
    what Home Assistant says; `push(inbox, message)`: a message to a screen (a coroutine), whether it went."""

    def __init__(self, folder, ask, drawing, state, platform, push, clock=time.monotonic, own=None, scope=None):
        self.path = folder / DATA if folder else None
        self.ask, self.drawing, self.state, self.platform, self.push, self.clock = ask, drawing, state, platform, push, clock
        self.own = own  # vacuum_picture.MapPictures, or None
        self.scope = scope or (lambda inbox: None)  # another one once a screen started again or has another layout
        self.lanes = {}  # (inbox, entity) -> (scope, grid, cells) of the lane that screen has
        kept = (atomic.read_json(self.path, 1) if self.path else None) or {}
        self.fixes = {key: Fix(value['size'], value['pairs'], value.get('exact')) for key, value in (kept.get('maps') or {}).items()
                      if isinstance(value, dict) and value.get('size') and isinstance(value.get('pairs'), list)}
        self.places = {}    # entity -> the robot's last place, in its own measure
        self.drawn = {}     # entity -> (map entity, Drawing) last seen
        self.settled = {}   # entity -> False from a run until it was asked where it came to rest
        self.told = {}      # entity -> the screens that draw it
        self.watching = {}  # entity -> {inbox: until when it shows the map}
        self.runs = {}      # entity -> the task that follows it
        self.paired = {}    # entity -> the mark of the picture that gave the last pair
        self.asked = {}     # entity -> when it was asked, the last day
        self.lately = {}    # entity -> of the last questions, whether they got lost
        self.quiet = {}     # entity -> until when it is not asked
        self.since = {}     # entity -> when its run started, None at rest
        self.trail = {}     # entity -> its last places, each [clock, place]
        self.looked_at = {}  # entity -> the mark of the picture that was read for a robot that says nothing

    def follows(self, entity):
        return self.platform(entity) in ROBOTS

    # ----- what a screen is told -----
    def lane(self, entity):
        """(columns, rows, cells): where it drove this run, from the line in its map, on a grid over the map as it is drawn with
        cells as large as the robot's own. None where the map has no line."""
        key, drawing = self.drawn.get(entity) or (None, None)
        colour = LINES.get(self.platform(entity))
        if not colour or not drawing or not drawing.flat:
            return None
        if self.has_own(entity):
            own = self.own.of(entity)
            columns, rows = round(self.own.cells(own)), round(self.own.cells(own) / self.own.shape(own))
            spots = self.own.spots(entity, drawing.driven(colour), drawing.sheet)
        else:
            columns, rows = round(drawing.w), round(drawing.h)
            spots = [((x - drawing.corner[0]) / drawing.w, (y - drawing.corner[1]) / drawing.h) for x, y in drawing.driven(colour)]
        if not 1 <= columns <= 1000 or not 1 <= rows <= 1000:
            return None
        return columns, rows, {int(y * rows) * columns + int(x * columns) for x, y in filter(None, spots) if 0 <= x < 1 and 0 <= y < 1}

    def has_own(self, entity):
        return bool(self.own and self.own.of(entity))

    def at(self, entity):
        """[x, y, shape, across]: the place in ten-thousandths of the map as it is drawn, the map's width to its height in
        thousandths, and how wide the robot is on it in ten-thousandths of its width (0 where a cell's size is not known);
        None while the place or the map is not known."""
        part = lambda v: int(round(min(1.0, max(0.0, v)) * 10000))
        body = lambda cells: int(round(BODY / ROBOTS[self.platform(entity)][2] / cells * 10000)) if self.follows(entity) else 0
        place, held = self.places.get(entity) if self.follows(entity) else None, self.drawn.get(entity)
        key, drawing = held or (None, None)
        fix = self.fixes.get(key) if place else None
        cell = fix.cell(place, ROBOTS[self.platform(entity)][2]) if fix and fix.size == drawing.sheet and drawing.flat else None
        if cell is None and drawing and drawing.flat and self.follows(entity):
            cell = drawing.robot_at  # it did not say yet, or is not laid on this map: where the last picture drew it
        if self.has_own(entity):
            # Its last picture says where a robot is that does not say so itself.
            seen = cell or (drawing.robot_at if drawing and not place else None)
            spot = self.own.spot(entity, place, seen, drawing.sheet if drawing else None)
            own = self.own.of(entity)
            return [part(spot[0]), part(spot[1]), int(round(self.own.shape(own) * 1000)), body(self.own.cells(own))] if spot else None
        if cell is None:
            return None
        x, y = (cell[0] - drawing.corner[0]) / drawing.w, (cell[1] - drawing.corner[1]) / drawing.h
        # Off the map: the pairs are wrong, or the map is another one. Better no robot than one in the neighbour's house.
        if not (-0.05 <= x <= 1.05 and -0.05 <= y <= 1.05):
            return None
        return [part(x), part(y), int(round(drawing.w / drawing.h * 1000)), body(drawing.w)]

    def shown(self, inbox, entity):
        """A tile of this robot goes out to a screen that draws it on its map: what `at` says."""
        if not self.follows(entity) and not self.has_own(entity):
            return None
        self.told.setdefault(entity, set()).add(inbox)
        drives = self.state(entity) in DRIVES
        if drives:
            self.settled[entity] = False
        # A run that ended while nobody looked: where it came to rest is asked all the same.
        if drives or (not drives and self.settled.get(entity) is False) or entity not in self.places or self.at(entity) is None:
            self.start(entity)
        return self.at(entity)

    def looked(self, inbox, entity):
        """Somebody has the robot's map before them on this screen."""
        self.watches(inbox, entity, LOOK_SECONDS)
        if self.state(entity) in DRIVES and (self.follows(entity) or self.has_own(entity)):
            self.start(entity)

    def watches(self, inbox, entity, seconds):
        held = self.watching.setdefault(entity, {})
        held[inbox] = max(held.get(inbox, 0), self.clock() + seconds)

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
        """Ask while it drives, and where it came to rest until it says the same place twice: its state may say it is in its
        dock a moment before it is. At rest from the start one answer is enough. A robot that keeps silent at rest is left
        alone until its tile goes out again."""
        if not self.follows(entity):
            # Only its pictures say where it is: read when its tile goes out, which a new picture does.
            held = await self.drawing(entity)
            if held:
                self.drawn[entity] = (held[0], held[2])
                await self.tell(entity)
            return
        drove, rests, before = self.settled.get(entity) is False, 0, None
        while True:
            began, drives = self.clock(), self.state(entity) in DRIVES
            if not self.may_ask(entity) or (drives and not self.wanted(entity)):
                # By the pictures of Home Assistant: a tile goes out with each new one.
                if drives:
                    self.places.pop(entity, None)
                if await self.seen(entity):
                    await self.tell(entity)
                return
            found = await self.locate(entity)
            if found or await self.seen(entity):
                await self.tell(entity)
            drove = drove or drives
            if not drives:
                rests, place = rests + 1, self.places.get(entity) if found else None
                if not drove or rests >= RESTS or (place is not None and place == before):
                    self.settled[entity] = True
                    return
                before = place
            await asyncio.sleep(max(REST, (self.gap(entity) if found else max(AGAIN, self.gap(entity))) - (self.clock() - began)))

    def wanted(self, entity):
        now = self.clock()
        screens = {inbox: until for inbox, until in self.watching.get(entity, {}).items() if until > now}
        self.watching[entity] = screens
        return bool(screens)

    def may_ask(self, entity):
        """Whether the robot's maker may be asked once more (the head of this file)."""
        now = self.clock()
        self.asked[entity] = [at for at in self.asked.get(entity, []) if now - at < 86400]
        return now >= self.quiet.get(entity, 0)

    def gap(self, entity):
        """Seconds from one question to the next: PACE for the first FREE of a day, then slower, to SLOWEST by DAY."""
        now = self.clock()
        asked = sum(now - at < 86400 for at in self.asked.get(entity, []))
        share = min(1.0, max(0.0, (asked - FREE) / (DAY - FREE)))
        return PACE + (SLOWEST - PACE) * share

    async def locate(self, entity):
        """Whether it said where it is."""
        self.asked.setdefault(entity, []).append(self.clock())
        began, settling = self.clock(), self.settling(entity)
        place = await self.answer(entity)
        if place is None:
            # A refusal comes at once (its first seconds of a run); one that got lost takes all its time; one in the first
            # SETTLING seconds of a run waited for a map that was still being made.
            lost = self.clock() - began >= ANSWER_SECONDS / 2 and not settling
            self.lately[entity] = [*self.lately.get(entity, []), lost][-LOST_OF:]
            if sum(self.lately[entity]) >= LOST:
                self.quiet[entity], self.lately[entity] = self.clock() + QUIET, []
                LOG.info('%s is not asked where it is for %d minutes: %d questions got no answer', entity, QUIET // 60, LOST)
            return False
        self.lately[entity] = [*self.lately.get(entity, []), False][-LOST_OF:]
        self.places[entity] = place
        now = self.clock()
        self.trail[entity] = [item for item in self.trail.get(entity, []) if now - item[0] <= TRAIL_SECONDS] + [(now, place)]
        await self.pair(entity, ROBOTS[self.platform(entity)][2])
        return True

    def settling(self, entity):
        """Whether its run started less than SETTLING seconds ago, as far as this app saw it start. One it found driving
        when it started counts as one that starts."""
        now = self.clock()
        if self.state(entity) not in DRIVES:
            self.since[entity] = None
            return False
        if self.since.get(entity) is None:
            self.since[entity] = now
        return now - self.since[entity] < SETTLING

    async def answer(self, entity):
        domain, service, _ = ROBOTS[self.platform(entity)]
        try:
            answer = await asyncio.wait_for(self.ask(domain, service, entity), ANSWER_SECONDS)
            place = (answer or {}).get(entity) or {}
            return float(place['x']), float(place['y'])
        except Exception as error:  # noqa: BLE001 - a robot that does not say leaves the map with its own picture
            LOG.debug('%s does not say where it is (%s)', entity, type(error).__name__)
            return None

    async def seen(self, entity):
        """The last picture of a robot that did not say a place since this app started (Roborock refuses after a long
        rest): where that drew it is what a screen starts from. Whether it is another picture than before."""
        held = None if entity in self.places else await self.drawing(entity)
        if not held or self.looked_at.get(entity) == held[1]:
            return False
        self.looked_at[entity] = held[1]
        self.drawn[entity] = (held[0], held[2])
        return True

    async def pair(self, entity, per_cell):
        """The place just heard beside the robot in the map's picture, once per picture."""
        held = await self.drawing(entity)
        if not held:
            return
        key, mark, drawing = held
        self.drawn[entity] = (key, drawing)
        if drawing.flat and drawing.robot_at is not None and self.paired.get(entity) != mark:
            self.lay(entity, key, mark, drawing, per_cell)
        fix = self.fixes.get(key)
        if self.own and fix and fix.exact and fix.size == drawing.sheet:
            self.own.laid(entity, fix.offset(), per_cell, drawing.sheet)

    def lay(self, entity, key, mark, drawing, per_cell):
        trail, now = self.trail.get(entity, []), self.clock()
        # At rest, and seen nowhere else the last minute: its state is up to half a minute late at both ends of a run, and so
        # is the picture.
        stands, first = self.state(entity) not in DRIVES, self.paired.get(entity) is None
        if stands and any(max(abs(a - b) for a, b in zip(place, self.places[entity])) > 2 * per_cell for at, place in trail if now - at <= MOVED_SECONDS):
            return
        self.paired[entity] = mark
        if first and not stands:
            return  # a picture from before this app looked says where the robot was then
        fix = self.fixes.get(key)
        if fix is None or fix.size != drawing.sheet:
            fix = self.fixes[key] = Fix(drawing.sheet)
        news = fix.add(drawing.robot_at, self.places[entity], per_cell, stands)
        if not stands and self.platform(entity) in LINES:
            sure = on_line(drawing, [place for _, place in trail], per_cell, LINES[self.platform(entity)], fix.offset() if fix.exact else None)
            news = (fix.settle(sure) if sure else False) or news
        if not news:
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
        for inbox in sorted(self.told.get(entity, set()) | set(self.watching.get(entity, {}))):
            try:
                if await self.push(inbox, {'v': 2, 'op': 'robot', 'e': entity, 'at': at}) and self.state(entity) in DRIVES:
                    await self.tell_lane(inbox, entity, at)
            except Exception as error:  # noqa: BLE001 - a screen that went away hears the next one
                LOG.debug('The robot did not reach %s (%s)', inbox, type(error).__name__)

    async def tell_lane(self, inbox, entity, at):
        """What its map has of this run and the screen does not: a few cells with each new map, all of it to a screen that
        started again or that knows another run."""
        lane = self.lane(entity)
        if not lane or not lane[2]:
            return
        columns, rows, cells = lane
        scope, grid, has = self.lanes.get((inbox, entity), (None, None, set()))
        # A run only adds to its line: one that lost half of it is another run.
        again = scope != self.scope(inbox) or grid != (columns, rows) or len(has & cells) * 2 < len(has)
        new = sorted(cells if again else cells - has)
        if not new:
            return
        has = set() if again else set(has)
        while new:
            count = len(new)
            while len(text := written(new[:count])) > LANE_BYTES:
                count = count * LANE_BYTES // len(text)
            if not await self.push(inbox, {'v': 2, 'op': 'robot', 'e': entity, 'at': at, 'w': [columns, rows, 1 if again else 0], 'l': text}):
                return
            has |= set(new[:count])
            new, again = new[count:], False
            self.lanes[(inbox, entity)] = (self.scope(inbox), (columns, rows), has)
