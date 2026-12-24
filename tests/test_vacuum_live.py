"""Where a robot is on its map while it cleans (screen_manager/app/vacuum_live.py): laid on the picture by itself, asked
only while it drives and is looked at, and told to the screens that draw it there."""
import asyncio
import io
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import vacuum_live  # noqa: E402
import vacuum_map  # noqa: E402

WALL, ROOM, OTHER, WHITE, HALO = (93, 109, 126, 255), (133, 193, 233, 255), (215, 137, 125, 255), (255, 255, 255, 255), (170, 255, 240, 255)
CELL = 4


def picture(robot, canvas=(200, 160), halo=False, line=()):
    """A robot's map as an integration draws it: two rooms in their walls, and the robot as a white disc at a cell of it."""
    from PIL import Image, ImageDraw
    w, h = canvas
    cells = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    px = cells.load()
    for x in range(40, 161):
        for y in range(30, 121):
            edge = x in (40, 100, 160) or y in (30, 120)
            px[x, y] = WALL if edge else ROOM if x < 100 else OTHER
    rx, ry = robot
    if halo:
        for x in range(rx - 6, rx + 7):
            for y in range(ry - 9, ry + 1):
                if (x - rx) ** 2 + (y - ry + 3) ** 2 <= 36 and px[x, y] != WALL:
                    px[x, y] = HALO
    for x in range(rx - 4, rx + 5):
        for y in range(ry - 4, ry + 5):
            if (x - rx) ** 2 + (y - ry) ** 2 <= 16:
                px[x, y] = WHITE
    out = io.BytesIO()
    full = cells.resize((w * CELL, h * CELL), Image.Resampling.NEAREST)
    if len(line) > 1:  # where it drove, as Roborock draws it
        ImageDraw.Draw(full).line([((x + 0.5) * CELL, (y + 0.5) * CELL) for x, y in line], fill=vacuum_live.LINES['roborock'] + (255,), width=4)
    full.save(out, 'PNG')
    return vacuum_map.read(out.getvalue())


def place_of(cell):
    """What a robot on that cell says: 50 a cell, from a corner of its own, up."""
    return {'x': (cell[0] + 0.5 + 460) * 50, 'y': (600 - cell[1] - 0.5) * 50}


class House:
    def __init__(self, folder=None, platform='roborock'):
        self.where, self.state, self.mark, self.drawn = (60, 40), 'docked', 'one', (60, 40)
        self.asked, self.told, self.now, self.answers, self.platform = 0, [], 1000.0, True, platform
        self.canvas, self.line = (200, 160), ()
        self.robots = vacuum_live.Robots(folder, self.ask, self.drawing, lambda entity: self.state, lambda entity: self.platform, self.push, clock=lambda: self.now)

    async def ask(self, domain, service, entity):
        self.asked += 1
        self.last = (domain, service)
        if not self.answers:
            raise RuntimeError('Something went wrong creating the map')
        return {entity: place_of(self.where)}

    async def drawing(self, entity):
        return 'image.map', self.mark, picture(self.drawn, self.canvas, line=self.line)

    async def push(self, inbox, message):
        self.told.append((inbox, message))
        return True

    async def once(self):
        """One question, as the loop asks it."""
        if await self.robots.locate('vacuum.robot'):
            await self.robots.tell('vacuum.robot')

    def cell(self):
        """The cell `at` points to, in the whole picture."""
        at = self.robots.at('vacuum.robot')
        drawing = self.robots.drawn['vacuum.robot'][1]
        return (at[0] / 10000 * drawing.w + drawing.corner[0], at[1] / 10000 * drawing.h + drawing.corner[1])


class Laid(unittest.IsolatedAsyncioTestCase):
    def near(self, house, cell, by=0.6):
        x, y = house.cell()
        self.assertLessEqual(max(abs(x - cell[0] - 0.5), abs(y - cell[1] - 0.5)), by, (x, y, cell))

    async def test_at_rest_one_answer_lays_the_robot_on_its_map(self):
        house = House()
        self.assertIsNone(house.robots.at('vacuum.robot'))
        await house.once()
        self.near(house, (60, 40))
        self.assertEqual(house.last, ('roborock', 'get_vacuum_current_position'))
        # It drives, and no new picture of the map is needed to see it.
        house.state = 'cleaning'
        for cell in ((80, 60), (120, 100), (150, 45)):
            house.where = cell
            await house.once()
            self.near(house, cell)

    async def test_a_run_that_was_on_its_way_waits_for_a_new_picture_and_rest_makes_it_exact(self):
        house = House()
        house.state, house.where = 'cleaning', (90, 90)
        await house.once()
        self.near(house, (60, 40))  # the picture is from before it drove here: where that has it, and not a guess
        house.mark, house.drawn, house.where = 'two', (90, 90), (94, 90)   # a second later than the picture
        await house.once()
        self.near(house, (90, 90), by=1)
        house.state, house.mark, house.drawn, house.where = 'docked', 'three', (60, 40), (60, 40)
        await house.once()
        self.assertFalse(house.robots.fixes['image.map'].exact, 'it was elsewhere a moment ago: it or the picture is late')
        house.mark, house.now = 'four', house.now + vacuum_live.MOVED_SECONDS + 1
        await house.once()
        house.state, house.where = 'cleaning', (130, 70)
        await house.once()
        self.near(house, (130, 70))

    async def test_a_late_picture_of_a_run_does_not_move_what_is_exact_and_a_map_that_lies_elsewhere_does(self):
        house = House()
        await house.once()
        house.state, house.mark, house.drawn, house.where = 'cleaning', 'two', (70, 60), (90, 60)
        await house.once()
        self.near(house, (90, 60))
        # Twice three metres off: the robot made its map anew.
        for mark, drawn in (('three', (150, 110)), ('four', (151, 110))):
            house.mark, house.drawn, house.where = mark, drawn, (60, 40)
            await house.once()
        self.near(house, (151, 110), by=2)

    async def test_another_size_of_map_is_laid_anew(self):
        house = House()
        await house.once()
        house.state, house.mark, house.canvas = 'cleaning', 'two', (220, 160)
        await house.once()
        self.assertEqual(house.robots.fixes['image.map'].size, (880, 640, CELL))

    async def test_what_is_known_is_kept_for_the_next_start(self):
        with tempfile.TemporaryDirectory() as tmp:
            house = House(Path(tmp))
            await house.once()
            again = House(Path(tmp))
            again.state, again.where = 'cleaning', (140, 80)
            await again.once()
            self.near(again, (140, 80))

    async def test_what_was_laid_on_cells_of_another_size_is_not_used(self):
        # A map full of lanes was once read as cells of one pixel: what was kept of that points four times as far.
        with tempfile.TemporaryDirectory() as tmp:
            house = House(Path(tmp))
            await house.once()
            path = Path(tmp) / vacuum_live.DATA
            path.write_text(path.read_text().replace(', 4], "exact"', '], "exact"').replace('[800, 640, 4]', '[800, 640]'))
            again = House(Path(tmp))
            self.assertEqual(again.robots.fixes['image.map'].size, (800, 640))
            await again.once()
            self.assertEqual(again.robots.fixes['image.map'].size, (800, 640, CELL))
            self.near(again, (60, 40))

    async def test_a_run_finds_the_exact_difference_by_itself(self):
        # Each picture is of a moment ago, so a place beside it is off by as far as the robot drove. Its line in the map is not.
        house = House()
        house.state = 'cleaning'
        track = [(50 + i * 5, 45) for i in range(9)] + [(90, 45 + i * 5) for i in range(1, 12)] + [(90 - i * 4, 100) for i in range(1, 10)] \
            + [(54, 100 - i * 5) for i in range(1, 9)]
        seen = []
        for i, cell in enumerate(track):
            house.where, house.now = cell, house.now + 2
            if i in (6, 18, 30):
                house.mark, house.drawn, house.line = str(i), track[i - 3], track[:i - 2]
            await house.once()
            fix = house.robots.fixes.get('image.map')
            seen.append((fix.exact, fix.offset()) if fix else None)
        self.assertFalse(seen[8][0], 'straight on it may have been anywhere along the line')
        self.assertEqual(seen[18], (True, (-460, 600)))
        self.assertEqual(seen[-1], (True, (-460, 600)))
        self.near(house, track[-1], by=0.1)

    async def test_a_picture_from_before_it_came_home_does_not_move_what_is_exact(self):
        # Home Assistant makes no new picture once a run is over, so the last one has the robot on its way; and then the app
        # starts again (2026-12-15: the robot was three metres off for a whole run).
        with tempfile.TemporaryDirectory() as tmp:
            house = House(Path(tmp))
            await house.once()
            again = House(Path(tmp))
            again.mark, again.drawn = 'late', (90, 100)
            await again.once()
            await again.once()
            again.state, again.where = 'cleaning', (130, 70)
            await again.once()
            self.near(again, (130, 70), by=0.1)

    async def test_what_is_exact_and_wrong_is_put_right_by_the_next_run(self):
        house = House()
        await house.once()
        fix = house.robots.fixes['image.map']
        fix.pairs = [(-450, 640)]
        house.state = 'cleaning'
        track = [(50 + i * 5, 45) for i in range(9)] + [(90, 45 + i * 5) for i in range(1, 12)] + [(90 - i * 4, 100) for i in range(1, 10)]
        for i, cell in enumerate(track):
            house.where, house.now = cell, house.now + 2
            if i in (6, 18):
                house.mark, house.drawn, house.line = str(i), track[i - 3], track[:i - 2]
            await house.once()
        self.assertEqual(fix.offset(), (-460, 600))
        self.near(house, track[-1], by=0.1)

    async def test_at_rest_on_the_same_spot_is_exact_and_kept(self):
        # A run ends in the dock: the pair at rest says what the run's last one said, and that it is exact.
        fix = vacuum_live.Fix((800, 640))
        place = place_of((60, 40))
        where = (place['x'], place['y'])
        self.assertTrue(fix.add((60.5, 40.5), where, 50, False))
        self.assertFalse(fix.add((60.5, 40.5), where, 50, False))
        self.assertTrue(fix.add((60.5, 40.5), where, 50, True))
        self.assertTrue(fix.exact)

    async def test_a_place_off_the_map_is_no_place(self):
        house = House()
        await house.once()
        house.state, house.where = 'cleaning', (400, 40)
        await house.once()
        self.assertIsNone(house.robots.at('vacuum.robot'))


class Followed(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.pace, self.again = vacuum_live.PACE, vacuum_live.AGAIN
        vacuum_live.PACE = vacuum_live.AGAIN = 0
        self.sleep, self.slept = asyncio.sleep, []

        async def sleep(seconds):
            self.slept.append(seconds)
            await self.sleep(0)
        vacuum_live.asyncio.sleep = sleep

    async def asyncTearDown(self):
        vacuum_live.PACE, vacuum_live.AGAIN = self.pace, self.again
        vacuum_live.asyncio.sleep = self.sleep

    async def test_a_robot_at_rest_is_asked_once_and_a_tile_without_a_robot_that_answers_is_left_alone(self):
        house = House()
        self.assertIsNone(house.robots.shown('text.screen', 'vacuum.robot'))
        await house.robots.runs['vacuum.robot']
        self.assertEqual(house.asked, 1)
        self.assertEqual([inbox for inbox, _ in house.told], ['text.screen'])
        at = house.robots.shown('text.screen', 'vacuum.robot')
        self.assertEqual(len(at), 4)
        drawing = house.robots.drawn['vacuum.robot'][1]
        self.assertEqual(at[3], round(7 / drawing.w * 10000), 'it is 35 cm wide: seven cells of five')
        self.assertTrue(house.robots.runs['vacuum.robot'].done(), 'its place is known: nothing is asked again')
        self.assertEqual(house.asked, 1)
        other = House(platform='ecovacs')
        self.assertIsNone(other.robots.shown('text.screen', 'vacuum.robot'))
        self.assertEqual((other.asked, other.robots.runs), (0, {}))

    async def test_it_is_followed_while_it_drives_and_once_more_where_it_rests(self):
        house = House()
        house.state = 'cleaning'
        house.robots.shown('text.screen', 'vacuum.robot')
        self.assertEqual(house.asked, 0, 'nobody looks')
        house.robots.looked('text.screen', 'vacuum.robot')
        for _ in range(30):
            await self.sleep(0.002)
        self.assertGreater(house.asked, 3)
        # Docked it says, while it is still on its way there, and then it keeps silent for a moment.
        task, way = house.robots.runs['vacuum.robot'], [(75, 60), (66, 50), None, (60, 40), (60, 40), (99, 99)]

        async def ask(domain, service, entity):
            cell = way.pop(0)
            if cell is None:
                raise RuntimeError('Something went wrong creating the map')
            return {entity: place_of(cell)}
        house.robots.ask, house.state = ask, 'docked'
        await asyncio.wait_for(task, 5)
        self.assertEqual(house.robots.places['vacuum.robot'], tuple(place_of((60, 40)).values()))
        self.assertEqual(way, [(99, 99)], 'it stands: nothing more is asked')

    async def test_a_run_nobody_saw_ends_where_it_came_to_rest(self):
        house = House()
        await house.once()
        house.state = 'cleaning'
        house.robots.shown('text.screen', 'vacuum.robot')
        asked, house.where, house.state = house.asked, (60, 41), 'docked'
        house.robots.shown('text.screen', 'vacuum.robot')
        await asyncio.wait_for(house.robots.runs['vacuum.robot'], 5)
        self.assertEqual(house.asked, asked + 2, 'until it says the same twice')
        self.assertEqual([inbox for inbox, _ in house.told], ['text.screen'] * 2)
        house.robots.shown('text.screen', 'vacuum.robot')
        self.assertEqual(house.asked, asked + 2)

    async def test_when_the_cloud_had_enough_the_pictures_say_where_it_is(self):
        house = House()
        await house.once()
        house.state, lost, real = 'cleaning', [False, True, False, True, True], house.robots.ask

        async def ask(domain, service, entity):
            if lost.pop(0) if lost else False:
                house.asked += 1
                house.now += 10
                raise TimeoutError
            return await real(domain, service, entity)
        house.robots.ask, house.where = ask, (80, 60)
        house.robots.since['vacuum.robot'] = house.now - vacuum_live.SETTLING  # a run that is under way
        house.robots.shown('text.screen', 'vacuum.robot')
        house.robots.looked('text.screen', 'vacuum.robot')
        with self.assertLogs('screen_manager', 'INFO') as log:
            await asyncio.wait_for(house.robots.runs['vacuum.robot'], 5)
        self.assertIn('is not asked', log.output[-1])
        asked = house.asked
        house.mark, house.drawn = 'two', (120, 100)
        house.robots.shown('text.screen', 'vacuum.robot')
        await asyncio.wait_for(house.robots.runs['vacuum.robot'], 5)
        self.assertEqual(house.asked, asked, 'not asked any more')
        x, y = house.cell()
        self.assertLess(max(abs(x - 120.5), abs(y - 100.5)), 0.3, 'it is where the picture has it')
        self.assertEqual(house.told[-1][1]['at'], house.robots.at('vacuum.robot'))
        house.now += vacuum_live.QUIET + 1
        self.assertTrue(house.robots.may_ask('vacuum.robot'))

    async def test_no_answer_while_a_run_starts_is_no_brake(self):
        house = House()
        await house.once()
        house.state, robots = 'cleaning', house.robots

        async def ask(domain, service, entity):
            house.now += 10  # Home Assistant's ten seconds, then 'Something went wrong creating the map'
            raise RuntimeError('Something went wrong creating the map')
        robots.ask = ask

        async def lost():
            await robots.locate('vacuum.robot')
        for _ in range(4):
            await lost()  # its first forty seconds: Roborock makes its map
        self.assertTrue(robots.may_ask('vacuum.robot'), 'the start of a run is no brake')
        house.now += vacuum_live.SETTLING
        await lost()
        await lost()
        self.assertTrue(robots.may_ask('vacuum.robot'), 'two lost as a run ends are no brake either')
        await lost()
        self.assertFalse(robots.may_ask('vacuum.robot'), 'three lost in a run that is under way are')
        house.state = 'docked'
        self.assertFalse(robots.settling('vacuum.robot'))
        house.state = 'cleaning'
        self.assertTrue(robots.settling('vacuum.robot'), 'the next run starts anew')

    async def test_a_day_of_questions_slows_it_down_and_never_stops_it(self):
        house = House()
        robots, now = house.robots, house.now
        self.assertEqual(robots.gap('vacuum.robot'), vacuum_live.PACE)
        robots.asked['vacuum.robot'] = [now - 10] * vacuum_live.FREE
        self.assertEqual(robots.gap('vacuum.robot'), vacuum_live.PACE, 'an hour of looking at full pace')
        robots.asked['vacuum.robot'] = [now - 10] * ((vacuum_live.FREE + vacuum_live.DAY) // 2)
        self.assertTrue(vacuum_live.PACE < robots.gap('vacuum.robot') < vacuum_live.SLOWEST)
        robots.asked['vacuum.robot'] = [now - 10] * (vacuum_live.DAY * 3)
        self.assertEqual(robots.gap('vacuum.robot'), vacuum_live.SLOWEST, 'slower, never stopped')
        self.assertTrue(robots.may_ask('vacuum.robot'))
        house.now += 86400
        self.assertEqual(robots.gap('vacuum.robot'), vacuum_live.PACE, 'a new day')

    async def test_nobody_looks_and_nothing_is_asked(self):
        house = House()
        house.state = 'cleaning'
        house.robots.shown('text.screen', 'vacuum.robot')
        self.assertEqual(house.asked, 0, 'nobody looks')
        house.robots.looked('text.screen', 'vacuum.robot')
        for _ in range(5):
            await self.sleep(0.002)
        house.now += vacuum_live.LOOK_SECONDS + 1
        await asyncio.wait_for(house.robots.runs['vacuum.robot'], 5)

    async def test_a_robot_without_an_answer_is_asked_on_at_a_slower_pace(self):
        house = House()
        house.state, house.answers = 'cleaning', False
        house.robots.shown('text.screen', 'vacuum.robot')
        house.robots.looked('text.screen', 'vacuum.robot')
        for _ in range(10):
            await self.sleep(0.002)
        self.assertGreater(house.asked, 1)
        self.assertEqual(len(house.told), 1, 'where its picture drew it, once')
        house.mark, house.drawn = 'two', (90, 90)
        for _ in range(10):
            await self.sleep(0.002)
        self.assertEqual(len(house.told), 2, 'and where the next picture does')
        house.answers, house.state = True, 'docked'
        await asyncio.wait_for(house.robots.runs['vacuum.robot'], 5)
        self.assertEqual(len(house.told), 4, 'and where it stands, said twice')

    async def test_a_robot_that_refuses_at_rest_stands_where_its_picture_has_it_and_is_asked_again(self):
        # The app started again in the night: nothing is known, and Roborock says nothing after a long rest.
        house = House()
        house.answers = False
        self.assertIsNone(house.robots.shown('text.screen', 'vacuum.robot'))
        await asyncio.wait_for(house.robots.runs['vacuum.robot'], 5)
        self.assertEqual((house.asked, len(house.told)), (1, 1))
        at = house.robots.shown('text.screen', 'vacuum.robot')
        self.assertEqual(at, house.told[0][1]['at'])
        await asyncio.wait_for(house.robots.runs['vacuum.robot'], 5)
        self.assertEqual((house.asked, len(house.told)), (2, 1), 'asked when its tile goes out, told once')


def read(text):
    """What a screen makes of vacuum_live.written (vacuum_live.h, drove)."""
    out, at, value, shift, there = [], 0, 0, 0, False
    for c in text:
        bits = ord(c) - 63
        value |= (bits & 31) << shift
        shift += 5
        if not bits & 32:
            out += range(at, at + value) if there else []
            at, value, shift, there = at + value, 0, 0, not there
    return out


class Lane(unittest.IsolatedAsyncioTestCase):
    def test_numbers_are_written_and_read(self):
        cells = [0, 1, 2, 40, 41, 999, 5000, 5001, 24999]
        self.assertEqual(read(vacuum_live.written(reversed(cells))), cells)
        self.assertEqual(vacuum_live.written([]), '')

    async def test_a_screen_gets_what_it_lacks_and_all_of_it_when_it_started_again(self):
        house = House()
        await house.once()
        house.state, session = 'cleaning', ['one']
        house.robots.scope = lambda inbox: session[0]
        house.robots.watches('text.screen', 'vacuum.robot', 900)
        lanes = lambda: [m for _, m in house.told if 'l' in m]
        house.mark, house.drawn, house.line = 'a', (80, 45), [(60, 45), (90, 45)]
        await house.once()
        first, = lanes()
        columns, rows, again = first['w']
        drawing = house.robots.drawn['vacuum.robot'][1]
        self.assertEqual((columns, rows, again), (drawing.w, drawing.h, 1))
        row = round(45 - drawing.corner[1]) * columns - round(drawing.corner[0])
        # A cell that the robot stands on has the robot's colours; the screen has the lane there from its places.
        self.assertTrue({row + x for x in range(61, 75)} <= set(read(first['l'])))
        await house.once()
        self.assertEqual(len(lanes()), 1, 'the same map has nothing new')
        house.mark, house.line = 'b', [(60, 45), (90, 45), (90, 70)]
        await house.once()
        self.assertEqual(lanes()[-1]['w'][2], 0)
        self.assertLess(len(read(lanes()[-1]['l'])), 45)
        self.assertIn(row + 90 + 20 * columns, read(lanes()[-1]['l']))
        session[0] = 'two'
        await house.once()
        self.assertEqual(lanes()[-1]['w'][2], 1, 'it started again: all of it')
        self.assertGreater(len(read(lanes()[-1]['l'])), 45)
        count = len(lanes())
        house.mark, house.line = 'c', [(60, 100), (70, 100)]
        await house.once()
        self.assertEqual((len(lanes()), lanes()[-1]['w'][2]), (count + 1, 1), 'another run')
        house.state, house.mark, house.line = 'docked', 'd', [(60, 100), (90, 100)]
        await house.once()
        self.assertEqual(len(lanes()), count + 1, 'nothing at rest')

    async def test_a_long_lane_goes_in_parts(self):
        house, most = House(), vacuum_live.LANE_BYTES
        self.addCleanup(setattr, vacuum_live, 'LANE_BYTES', most)
        vacuum_live.LANE_BYTES = 20
        await house.once()
        house.robots.watches('text.screen', 'vacuum.robot', 900)
        house.state, house.mark, house.drawn = 'cleaning', 'a', (80, 45)
        house.line = [(60, 45 + i * 4 + k) for i in range(8) for k in (0,)] + [(95, 100), (45, 60)]
        await house.once()
        parts = [m for _, m in house.told if 'l' in m]
        self.assertGreater(len(parts), 2)
        self.assertEqual([m['w'][2] for m in parts], [1] + [0] * (len(parts) - 1))
        self.assertTrue(all(len(m['l']) <= 20 for m in parts))
        self.assertEqual(sorted(cell for m in parts for cell in read(m['l'])), sorted(house.robots.lane('vacuum.robot')[2]))


class Bare(unittest.TestCase):
    def test_the_map_without_its_robot_is_floor_where_it_stood_and_empty_outside(self):
        drawing = picture((60, 35), halo=True)
        with_robot, bare = drawing.styled(False), drawing.styled(False, bare=True)
        self.assertEqual(with_robot.size, bare.size)
        self.assertNotEqual(with_robot.tobytes(), bare.tobytes())
        g, (left, top) = drawing.g, drawing.corner
        at = lambda image, x, y: image.getpixel((int((x - left + 0.5) * g), int((y - top + 0.5) * g)))
        room = at(bare, 80, 80)
        for x in range(54, 67):
            for y in range(32, 41):
                self.assertEqual(at(bare, x, y), room, (x, y))
        colours = {c for _, c in bare.getcolors(1 << 20)}
        self.assertNotIn(HALO, colours)
        self.assertNotIn(WHITE, colours)

    def test_a_robot_in_its_dock_hides_no_wall(self):
        # A Roborock's dock lies over the wall, half of it outside: a mark that lets through what is under it.
        from PIL import Image, ImageDraw
        clean = picture((60, 60))
        image = Image.new('RGBA', clean.canvas, (0, 0, 0, 0))
        image.paste(clean.full, (40 * CELL, 30 * CELL))
        over = Image.new('RGBA', image.size, (0, 0, 0, 0))
        ImageDraw.Draw(over).pieslice((70 * CELL, 24 * CELL, 82 * CELL, 36 * CELL), 180, 360, fill=(102, 254, 218, 127))
        image.alpha_composite(over)
        px, mark = image.load(), over.load()
        for y in range(30 * CELL):  # outside there is nothing to mix it with
            for x in range(image.width):
                if mark[x, y][3]:
                    px[x, y] = (102, 254, 218, 127)
        ImageDraw.Draw(image).ellipse((71 * CELL, 29 * CELL, 81 * CELL, 39 * CELL), fill=WHITE, outline=(0, 0, 0, 255))
        out = io.BytesIO()
        image.save(out, 'PNG')
        docked = vacuum_map.read(out.getvalue())
        left, top = round(docked.corner[0]), round(docked.corner[1])
        row = [docked.cells[(30 - top) * docked.w + x - left] for x in range(41, 100)]
        self.assertEqual(set(row), {WALL}, 'the wall goes on behind it')
        self.assertEqual({docked.cells[y * docked.w + x] for y in range(30 - top) for x in range(docked.w)}, {(0, 0, 0, 0)}, 'nothing outside')
        self.assertLess(max(abs(docked.robot_at[0] - 76), abs(docked.robot_at[1] - 34)), 0.3)

    def test_after_a_whole_run_its_lanes_are_no_room_and_the_grid_stays(self):
        # Roborock draws where it drove, between the cells: after a run a fifth of the map is that colour.
        from PIL import Image, ImageDraw
        clean = picture((60, 60))
        image = Image.new('RGBA', clean.canvas, (0, 0, 0, 0))
        image.paste(clean.full, (40 * CELL, 30 * CELL))
        pen, lane = ImageDraw.Draw(image), (147, 194, 238, 255)
        for side, (left, right) in enumerate(((44, 97), (103, 157))):
            for row in range(34, 117, 4):
                pen.rectangle((left * CELL + 1, row * CELL + 1, right * CELL + 2, row * CELL + 6), fill=lane)
        for x, y in ((70, 60), (72, 62)):  # where lanes lie side by side: no room near
            pen.rectangle((x * CELL + 1, y * CELL + 1, (x + 4) * CELL, (y + 9) * CELL + 2), fill=lane)
        out = io.BytesIO()
        image.save(out, 'PNG')
        driven = vacuum_map.read(out.getvalue())
        self.assertEqual((driven.g, driven.rooms), (CELL, clean.rooms))
        self.assertNotIn(lane, driven.cells)
        same = sum(a == b for a, b in zip(driven.cells, clean.cells)) / len(clean.cells)
        self.assertGreater(same, 0.98)

    def test_a_map_without_a_robot_is_the_same_either_way(self):
        drawing = picture((60, 60))
        drawing.robot = None
        self.assertEqual(drawing.styled(True).tobytes(), drawing.styled(True, bare=True).tobytes())


if __name__ == '__main__':
    unittest.main()
