"""A print as it is being built (plate_model.py): the height of every part of a slicer's picture from its view from above,
and the picture at a moment of the print. The plates here are boxes, drawn as Bambu Studio and Orca draw a plate (the
camera and the lamps of plate_model's own words), so what is where is known."""
import importlib.util
import io
import math
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
HAS_PIL = importlib.util.find_spec('PIL') is not None
R2 = math.sqrt(2)
SIDE = 512
# A low block in front (to the right, as the camera sees it) and a high one behind it, in mm: x0, x1, y0, y1, height.
STEP = ((20, 60, -60, -20, 20), (-60, -20, 20, 60, 60))


class Plate:
    """Boxes on a plate, seen by the slicer: `picture`, `above`, and where a point of the plate lies in the picture."""

    def __init__(self, boxes, colour=(230, 120, 40)):
        from PIL import Image, ImageDraw
        x0, x1 = min(b[0] for b in boxes), max(b[1] for b in boxes)
        y0, y1 = min(b[2] for b in boxes), max(b[3] for b in boxes)
        self.top = max(b[4] for b in boxes)
        wide, into = (x1 - x0 + y1 - y0) / R2, (y1 - y0 + x1 - x0) / R2
        self.scale = SIDE / 1.025 / max(1.2 * wide, (1.2 * into + 1.4 * self.top) / R2)
        self.middle = (x0 + x1 + y0 + y1) / 2 / R2, ((y0 + y1 - x0 - x1) / 2 / R2 + self.top / 2) / R2
        self.picture, self.above = Image.new('RGBA', (SIDE, SIDE)), Image.new('RGBA', (SIDE, SIDE))
        draw, seen = ImageDraw.Draw(self.picture), ImageDraw.Draw(self.above)
        for a, b, c, d, h in sorted(boxes, key=lambda box: box[0] - box[2]):   # the far ones first
            for light, corners in ((.893, ((a, c, h), (b, c, h), (b, d, h), (a, d, h))),      # the top
                                   (.53, ((a, c, 0), (b, c, 0), (b, c, h), (a, c, h))),       # the side to the front
                                   (.53, ((b, c, 0), (b, d, 0), (b, d, h), (b, c, h)))):      # the side to the right
                draw.polygon([self.at(*p) for p in corners], tuple(round(v * light) for v in colour) + (255,))
            seen.rectangle((256 + a * 2, 256 - d * 2, 255 + b * 2, 255 - c * 2), (236, 0, 0, 255))

    def at(self, x, y, z):
        return (SIDE / 2 + ((x + y) / R2 - self.middle[0]) * self.scale,
                SIDE / 2 - (((y - x) / R2 + z) / R2 - self.middle[1]) * self.scale)


@unittest.skipUnless(HAS_PIL, 'Pillow')
class Heights(unittest.TestCase):
    def height(self, model, plate, *point):
        u, v = plate.at(*point)
        return (model.height.resize((SIDE, SIDE)).getpixel((round(u), round(v))) - 1) / 254 * plate.top

    def test_the_height_of_every_part(self):
        import plate_model
        plate = Plate(STEP)
        model = plate_model.read(plate.picture, plate.above)
        self.assertIsNotNone(model.camera)
        self.assertAlmostEqual(model.camera.top / 2, 60, delta=3)     # two pixels of the view from above to a mm
        for point, high in (((40, -40, 20), 20), ((-40, 40, 60), 60), ((40, -60, 10), 10), ((-20, 40, 30), 30), ((-40, 20, 50), 50)):
            self.assertAlmostEqual(self.height(model, plate, *point), high, delta=4, msg=str(point))

    def test_a_level_line_without_the_view_from_above(self):
        import plate_model
        from PIL import Image
        plate = Plate(STEP)
        broken = Image.new('RGBA', (SIDE, SIDE))
        for above in (None, broken, plate.above.crop((0, 0, 512, 300))):
            model = plate_model.read(plate.picture, above)
            self.assertIsNone(model.camera)
            _, high, _, low = plate.picture.getbbox()
            self.assertEqual(model.height.getpixel((round(plate.at(-40, 40, 60)[0]), high + 2)) > 245, True)
        self.assertIsNone(plate_model.read(broken, plate.above))


@unittest.skipUnless(HAS_PIL, 'Pillow')
class Moments(unittest.TestCase):
    def setUp(self):
        import plate_model
        self.plate, self.module = Plate(STEP), plate_model
        self.model = plate_model.read(self.plate.picture, self.plate.above)

    def point(self, image, *point):
        """The pixel of a point of the plate in a drawn picture, which is cut to the model."""
        left, high, right, low = self.plate.picture.getbbox()
        reach, (u, v) = max(right - left, low - high) * .53, self.plate.at(*point)
        side = image.width / (2 * reach)
        return image.getpixel((round((u - (left + right) / 2 + reach) * side), round((v - (high + low) / 2 + reach) * side)))

    def test_what_is_built_stands_and_the_rest_is_glass(self):
        half = self.module.draw(self.model, .5, 300)
        self.assertEqual((half.mode, half.size), ('RGBA', (300, 300)))
        self.assertGreater(self.point(half, 40, -40, 20)[3], 250, 'the low block is finished')
        self.assertGreater(self.point(half, -20, 40, 15)[3], 250, 'the foot of the high one')
        self.assertLess(self.point(half, -40, 58, 60)[3], 110, 'its head is still to come')
        self.assertGreater(self.point(half, -40, 40, 30)[0], self.point(half, -40, 40, 30)[2] + 60, 'the layer it is at, molten')
        self.assertEqual(half.getpixel((2, 2))[3], 0, 'nothing beside the model')

    def test_nothing_yet_and_finished(self):
        self.assertLess(self.module.draw(self.model, 0, 300).getchannel('A').getextrema()[1], 130)
        done = self.module.draw(self.model, 1, 300)
        for point in ((40, -40, 20), (-40, 40, 58), (-20, 40, 50)):
            self.assertEqual(self.point(done, *point)[3], 255, point)

    def test_more_stands_at_every_step(self):
        solid = [sum(self.module.draw(self.model, n / 10, 120).getchannel('A').histogram()[250:]) for n in range(11)]
        self.assertEqual(solid, sorted(solid))

    def test_a_black_model_is_seen_on_a_dark_card(self):
        plate = Plate(STEP, (22, 22, 22))
        model = self.module.read(plate.picture, plate.above)
        self.plate = plate
        self.assertGreater(min(self.point(self.module.draw(model, 1, 300, dark=True), 40, -40, 20)[:3]), 90)
        self.assertLess(max(self.point(self.module.draw(model, 1, 300, dark=False), 40, -40, 20)[:3]), 100)

    def test_from_the_bytes_home_assistant_gives(self):
        def png(image):
            out = io.BytesIO()
            image.save(out, 'PNG')
            return out.getvalue()
        self.assertIsNotNone(self.module.read_bytes(png(self.plate.picture), png(self.plate.above)).camera)
        self.assertIsNone(self.module.read_bytes(png(self.plate.picture), b'no picture').camera)


@unittest.skipUnless(HAS_PIL, 'Pillow')
class Strange(unittest.TestCase):
    """The pictures come from a printer or its cloud: whatever they are, a model or none, soon and small."""

    def test_any_picture_gives_a_drawing_or_nothing(self):
        import random
        import plate_model
        from PIL import Image, ImageDraw

        def block(side, *box):
            image = Image.new('RGBA', (side, side))
            ImageDraw.Draw(image).rectangle([round(v * side) for v in box], (230, 120, 40, 255))
            return image
        dice = random.Random(7)
        noise = [Image.frombytes('RGBA', (512, 512), dice.randbytes(512 * 512 * 4)) for _ in range(2)]
        for picture, above in ((block(512, 0, 0, 1, 1), block(512, .5, .5, .501, .501)), (block(512, .5, .5, .501, .501), block(512, 0, 0, 1, 1)),
                               (block(1, 0, 0, 1, 1), block(1, 0, 0, 1, 1)), (block(1600, .5, .5, .5, .5), None), noise,
                               (block(1600, .1, .1, .9, .9), block(1600, 0, 0, 1, 1)), (Image.new('L', (40, 900), 200), None)):
            model = plate_model.read(picture, above)
            if model is None:
                continue
            self.assertLessEqual(max(model.picture.size), plate_model.KEPT)
            if model.camera:
                self.assertLessEqual(max(model.camera.footprint.size), plate_model.KEPT)
            for done in (0, .001, .5, 1):
                self.assertEqual(plate_model.draw(model, done, 90, layers=99999).size, (90, 90))

    def test_a_picture_that_is_not_square_keeps_its_shape(self):
        import plate_model
        from PIL import Image
        drawn = plate_model.draw(plate_model.read(Image.new('RGB', (900, 300), (200, 90, 40))), 1, 300).getchannel('A')
        left, high, right, low = drawn.point(lambda v: 255 * (v > 127)).getbbox()
        self.assertAlmostEqual((right - left) / (low - high), 3, delta=.15)

    def test_a_filter_in_strips_is_the_same_picture(self):
        import random
        import plate_model
        from PIL import Image, ImageFilter
        for wide, size in ((9, (150, 200)), (5, (64, 65)), (9, (20, 3))):
            image = Image.frombytes('L', size, random.Random(3).randbytes(size[0] * size[1]))
            self.assertEqual(plate_model._strips(image, wide).tobytes(), image.filter(ImageFilter.MedianFilter(wide)).tobytes(), size)

    def test_one_at_a_time_however_many_ask(self):
        import asyncio
        import threading
        import time
        import picture_sources
        at_once, most, lock = 0, 0, threading.Lock()

        def work():
            nonlocal at_once, most
            with lock:
                at_once += 1
                most = max(most, at_once)
            time.sleep(.01)
            with lock:
                at_once -= 1

        async def ask():
            snapshots = picture_sources.Snapshots(None)
            await asyncio.gather(*(snapshots.model_work(work) for _ in range(6)))
        asyncio.run(ask())
        self.assertEqual(most, 1)

    def test_a_giant_is_refused_from_its_header(self):
        import struct
        import zlib
        import plate_model

        def chunk(kind, data):
            return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
        giant = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 9000, 9000, 8, 6, 0, 0, 0)) + chunk(b'IDAT', b'')
        with self.assertRaises(ValueError):
            plate_model.read_bytes(giant)


if __name__ == '__main__':
    unittest.main()
