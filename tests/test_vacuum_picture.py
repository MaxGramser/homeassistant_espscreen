"""A floor plan of one's own under a robot (screen_manager/app/vacuum_picture.py): the map handed out to draw over, the
picture that comes back on the same walls, and the robot where it is on it."""
import io
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
sys.path.insert(0, str(ROOT))
import vacuum_picture  # noqa: E402
from tests.test_vacuum_live import House, picture  # noqa: E402

ROBOT = 'vacuum.robot'


def image(size, color=(20, 120, 80), mode='RGB', marks=()):
    """A picture of one colour with squares on it: (x, y, half, colour)."""
    from PIL import Image, ImageDraw
    out = Image.new(mode, size, color)
    draw = ImageDraw.Draw(out)
    for x, y, half, paint in marks:
        draw.rectangle((x - half, y - half, x + half, y + half), fill=paint)
    data = io.BytesIO()
    out.save(data, 'PNG')
    return data.getvalue()


def opened(data):
    from PIL import Image
    return Image.open(io.BytesIO(data)).convert('RGB')


class Own(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.kept = vacuum_picture.MapPictures(self.folder)
        self.map = picture((60, 40))

    def test_the_map_goes_out_clean_and_three_to_two_with_its_place_written_down(self):
        sheet = opened(self.kept.handed_out(ROBOT, self.map))
        self.assertEqual(sheet.size, (1536, 1024))
        self.assertEqual(sheet.getpixel((2, 2)), (255, 255, 255))
        x, y, w, h = vacuum_picture.frame_of(self.map)['cells']
        # A wall of the map stands where the frame says its cell is, and no robot is drawn in its room.
        at = lambda cell: (round((cell[0] + 0.5 - x) / w * 1536), round((cell[1] + 0.5 - y) / h * 1024))
        self.assertNotEqual(sheet.getpixel(at((100, 75))), sheet.getpixel(at((80, 75))))
        self.assertEqual(sheet.getpixel(at((60, 40))), sheet.getpixel(at((80, 75))), 'without its robot')

    def test_a_picture_of_the_same_shape_lies_on_the_walls_whatever_its_size(self):
        self.kept.handed_out(ROBOT, self.map)
        x, y, w, h = vacuum_picture.frame_of(self.map)['cells']
        for size in ((1536, 1024), (768, 512), (3072, 2048)):
            there = (round((130.5 - x) / w * size[0]), round((80.5 - y) / h * size[1]))
            meta = self.kept.add(ROBOT, image(size, marks=[(*there, size[0] // 60, (250, 0, 0))]), self.map)
            self.assertEqual(meta['fit'], [0.0, 0.0, 1.0, 1.0])
            box = (500, 300)
            out = opened(self.kept.render(ROBOT, box, 0x101418))
            spot = self.kept.spot(ROBOT, cell=(130.5, 80.5), sheet=self.map.sheet)
            shape = self.kept.shape(meta)
            width, height = (box[0], box[0] / shape) if box[0] / shape <= box[1] else (box[1] * shape, box[1])
            found = out.getpixel((round((box[0] - width) / 2 + spot[0] * width), round((box[1] - height) / 2 + spot[1] * height)))
            self.assertGreater(found[0], 200, (size, found))

    def test_a_screen_that_does_not_draw_the_robot_gets_it_in_the_picture(self):
        self.kept.handed_out(ROBOT, self.map)
        self.kept.add(ROBOT, image((1536, 1024), (20, 120, 80), marks=[(700, 500, 40, (250, 0, 0))]), self.map)
        bare, with_robot = self.kept.drawn(ROBOT), self.kept.drawn(ROBOT, self.map)
        self.assertNotEqual(bare[0], with_robot[0], 'another picture')
        self.assertNotEqual(with_robot[0], self.kept.drawn(ROBOT, picture((80, 70)))[0], 'and another once it stands elsewhere')
        box = (600, 400)
        x, y = self.kept.spot(ROBOT, cell=self.map.robot_at, sheet=self.map.sheet)
        shape = self.kept.shape(self.kept.of(ROBOT))
        w, h = (box[0], box[0] / shape) if box[0] / shape <= box[1] else (box[1] * shape, box[1])
        at = (round((box[0] - w) / 2 + x * w) + 4, round((box[1] - h) / 2 + y * h) + 5)
        self.assertGreater(min(opened(with_robot[1](box, 0)).getpixel(at)), 180)
        self.assertLess(max(opened(bare[1](box, 0)).getpixel(at)), 130)

    def test_it_belongs_to_the_robot_and_to_the_map_it_is_on(self):
        on = {ROBOT: 'image.down'}
        kept = vacuum_picture.MapPictures(self.folder, on.get)
        down = kept.add(ROBOT, image((1536, 1024)), self.map)
        self.assertEqual(sorted(path.name for path in kept.dir.iterdir()), ['vacuum.robot~image.down.json', 'vacuum.robot~image.down.png'])
        on[ROBOT] = 'image.up'
        self.assertIsNone(kept.of(ROBOT), 'another floor has its own, or the map of the robot')
        up = kept.add(ROBOT, image((1536, 1024), (200, 30, 30)), self.map)
        on[ROBOT] = 'image.down'
        self.assertEqual(kept.of(ROBOT)['digest'], down['digest'])
        on[ROBOT] = None
        self.assertEqual(kept.of(ROBOT)['digest'], down['digest'], 'a map that is not there for a moment: the one it was on')
        on[ROBOT] = 'image.up'
        kept.remove(ROBOT)
        on[ROBOT] = 'image.down'
        self.assertIsNotNone(kept.of(ROBOT))
        self.assertNotEqual(up['digest'], down['digest'])
        again = vacuum_picture.MapPictures(self.folder, on.get)
        self.assertEqual(again.of(ROBOT)['digest'], down['digest'])
        on[ROBOT] = 'image.../../x'
        self.assertEqual(again.key(ROBOT), 'vacuum.robot~image.down', 'never a name that leaves the folder')

    def test_another_shape_lies_whole_in_the_middle_and_can_be_moved(self):
        meta = self.kept.add(ROBOT, image((1000, 1000)), self.map)
        self.assertEqual([round(v, 4) for v in meta['fit']], [0.1667, 0, 0.6667, 1])
        before = self.kept.mark(meta)
        moved = self.kept.place(ROBOT, [0.1, 0.1, 0.8, 1.2])
        self.assertNotEqual(self.kept.mark(moved), before, 'a screen asks for it again')
        for wrong in (None, [1, 2, 3], [0, 0, 0, 1], [0, 0, True, 1], [0, 0, float('nan'), 1], ['0', 0, 1, 1]):
            with self.assertRaises(ValueError):
                self.kept.place(ROBOT, wrong)
        again = vacuum_picture.MapPictures(self.folder)
        self.assertEqual(again.of(ROBOT)['fit'], [0.1, 0.1, 0.8, 1.2], 'kept for the next start')

    def test_a_plain_ground_around_it_goes_and_a_room_of_its_colour_stays(self):
        white, wall = (255, 255, 255), (60, 60, 70)
        self.kept.add(ROBOT, image((1536, 1024), white, marks=[(768, 512, 400, wall), (768, 512, 360, white)]), self.map)
        from PIL import Image
        kept = Image.open(io.BytesIO(self.kept.raw(ROBOT)))
        self.assertEqual(kept.getpixel((10, 10))[3], 0)
        self.assertEqual(kept.getpixel((768, 512)), (*white, 255))
        self.assertEqual(kept.getpixel((388, 512)), (*wall, 255))
        # A photo, without one colour around it, stays whole.
        from PIL import ImageDraw
        photo = Image.linear_gradient('L').resize((900, 600)).convert('RGB')
        ImageDraw.Draw(photo).rectangle((0, 0, 80, 600), fill=(200, 30, 30))
        data = io.BytesIO()
        photo.save(data, 'PNG')
        self.kept.add(ROBOT, data.getvalue(), self.map)
        self.assertEqual(Image.open(io.BytesIO(self.kept.raw(ROBOT))).getchannel('A').getextrema(), (255, 255))

    def test_what_is_no_picture_or_no_robot_is_refused_and_removing_gives_the_robots_map_back(self):
        for wrong in (b'', b'<svg/>', image((100, 80))[:60]):
            with self.assertRaises(ValueError):
                self.kept.add(ROBOT, wrong, self.map)
        for name in ('vacuum.../../x', 'light.robot', '../x', None):
            with self.assertRaises(ValueError):
                self.kept.add(name, image((30, 20)), self.map)
            self.assertIsNone(self.kept.of(name))
        self.assertIsNone(self.kept.of(ROBOT))
        self.kept.add(ROBOT, image((300, 200)), self.map)
        self.assertTrue(self.kept.drawn(ROBOT))
        self.kept.remove(ROBOT)
        self.assertIsNone(self.kept.of(ROBOT))
        self.assertIsNone(self.kept.raw(ROBOT))
        self.assertEqual(list((self.folder / 'vacuum_maps').glob('*.png')), [])


class Driving(unittest.IsolatedAsyncioTestCase):
    def house(self, platform='roborock'):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        house = House(platform=platform)
        house.robots.own = vacuum_picture.MapPictures(Path(folder.name))
        house.robots.own.add(ROBOT, image((1536, 1024)), picture((60, 40)))
        return house

    def near(self, house, cell, by=0.7):
        own, at = house.robots.own, house.robots.at(ROBOT)
        x, y, w, h = own.of(ROBOT)['frame']['cells']
        vx, vy, vw, vh = own.of(ROBOT)['frame']['view']
        found = ((vx + at[0] / 10000 * vw) * w + x, (vy + at[1] / 10000 * vh) * h + y)
        self.assertLessEqual(max(abs(found[0] - cell[0] - 0.5), abs(found[1] - cell[1] - 0.5)), by, (found, cell))

    async def test_the_robot_drives_on_it_and_a_map_made_larger_does_not_move_it(self):
        house = self.house()
        await house.once()
        self.near(house, (60, 40))
        house.state = 'cleaning'
        for cell in ((80, 60), (150, 100)):
            house.where = cell
            await house.once()
            self.near(house, cell)
        self.assertIn('measure', house.robots.own.of(ROBOT)['frame'])
        house.canvas, house.mark, house.where = (260, 160), 'two', (120, 70)
        await house.once()
        self.near(house, (120, 70))

    async def test_a_robot_that_does_not_say_where_it_is_stands_where_its_last_picture_has_it(self):
        house = self.house('dreame_vacuum')
        self.assertFalse(house.robots.follows(ROBOT))
        house.robots.shown('text.screen', ROBOT)
        for _ in range(20):
            await __import__('asyncio').sleep(0)
        self.near(house, (60, 40), by=1.5)
        self.assertEqual(house.asked, 0, 'it is asked nothing')

    async def test_without_one_the_robots_map_is_what_it_was(self):
        house = self.house()
        house.robots.own.remove(ROBOT)
        await house.once()
        at = house.robots.at(ROBOT)
        x, y = house.cell()
        self.assertLessEqual(max(abs(x - 60.5), abs(y - 40.5)), 0.6, at)


if __name__ == '__main__':
    unittest.main()
