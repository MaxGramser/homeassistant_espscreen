"""The progressive JPEGs of the SD card (components/sd_card/progressive.h), against Pillow's own decoder: every scale, the
usual samplings, grey, odd sizes, restart markers, the turns, and files that are cut off or damaged."""
import io
import random
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageStat

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "components/sd_card/progressive.h"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
// program FILE K TURN OUT: prints "width height bytes", writes the photo's RGB565.
int main(int, char **argv) {
  FILE *f = std::fopen(argv[1], "rb");
  std::vector<uint8_t> data;
  for (int c; (c = std::fgetc(f)) != EOF;) data.push_back(static_cast<uint8_t>(c));
  std::fclose(f);
  auto photo = std::make_unique<photo_fit::Progressive>();
  if (!photo->open(data.data(), data.size())) { std::puts("no"); return 0; }
  const int k = std::atoi(argv[2]), turn = std::atoi(argv[3]);
  std::vector<int16_t> room(photo->bytes(k) / 2);
  if (!photo->read(k, room.data())) { std::puts("empty"); return 0; }
  int w = photo->side(photo->width, k), h = photo->side(photo->height, k);
  std::vector<uint16_t> out(static_cast<size_t>(w) * h);
  photo->draw(out.data(), turn);
  if (turn % 180) std::swap(w, h);
  std::printf("%d %d %zu\n", w, h, photo->bytes(k));
  f = std::fopen(argv[4], "wb");
  std::fwrite(out.data(), 2, out.size(), f);
  std::fclose(f);
}
'''


def picture(size, mode='RGB'):
    """Something with soft slopes, edges and colours, as a photo has."""
    width, height = size
    image = Image.new('RGB', size)
    slope = Image.linear_gradient('L').resize(size)
    image.paste(Image.merge('RGB', (slope, slope.transpose(Image.Transpose.FLIP_TOP_BOTTOM), slope.rotate(180))))
    draw = ImageDraw.Draw(image)
    rng = random.Random(7)
    for _ in range(12):
        x, y, r = rng.randrange(width), rng.randrange(height), rng.randrange(8, max(9, min(size) // 3))
        draw.ellipse((x - r, y - r, x + r, y + r), fill=tuple(rng.randrange(256) for _ in range(3)))
    return image.filter(ImageFilter.GaussianBlur(3)).convert(mode)


@unittest.skipUnless(shutil.which('clang++') or shutil.which('g++'), 'needs a C++ compiler')
class ProgressivePhotos(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.folder.cleanup)
        cls.program = Path(cls.folder.name) / 'progressive'
        source = cls.program.with_suffix('.cpp')
        source.write_text(PROGRAM)
        subprocess.run([shutil.which('clang++') or 'g++', '-std=c++17', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-parentheses',
                        '-fsanitize=address,undefined', f'-I{ROOT}', str(source), '-o', str(cls.program)], check=True)

    def decoded(self, data, k, turn=0):
        path, out = Path(self.folder.name) / 'in.jpg', Path(self.folder.name) / 'out.raw'
        path.write_bytes(data)
        out.unlink(missing_ok=True)
        done = subprocess.run([str(self.program), str(path), str(k), str(turn), str(out)], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr[:2000])
        if not out.exists():
            return None
        width, height, _ = map(int, done.stdout.split())
        raw = out.read_bytes()
        rgb = bytearray()
        for i in range(0, len(raw), 2):
            v = raw[i] | raw[i + 1] << 8
            rgb += bytes(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
        return Image.frombytes('RGB', (width, height), bytes(rgb))

    @staticmethod
    def saved(image, **how):
        data = io.BytesIO()
        image.save(data, 'JPEG', quality=88, progressive=True, **how)
        return data.getvalue()

    def close(self, got, wanted, colour):
        """The photo as Pillow has it: its brightness within a level or two, its place exact (a shift of one pixel is
        worse in every direction), its colours within `colour`: JPEG keeps those coarser, and Pillow smooths between
        them where the screen, which brings the photo down further, does not."""
        width, height = (min(a, b) for a, b in zip(got.size, wanted.size))
        self.assertLessEqual(max(abs(a - b) for a, b in zip(got.size, wanted.size)), 1)
        got, wanted = got.crop((0, 0, width, height)), wanted.convert('RGB').crop((0, 0, width, height))
        off = ImageStat.Stat(ImageChops.difference(got.convert('L'), wanted.convert('L'))).mean[0]
        self.assertLess(off, 2.5, 'brightness')
        self.assertLess(max(ImageStat.Stat(ImageChops.difference(got, wanted)).mean), colour, 'colour')
        if min(width, height) > 20:
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                box = (1, 1, width - 1, height - 1)
                moved = tuple(a + b for a, b in zip(box, (dx, dy, dx, dy)))
                self.assertGreater(ImageStat.Stat(ImageChops.difference(got.convert('L').crop(box), wanted.convert('L').crop(moved))).mean[0],
                                   off, f'shifted by {dx}, {dy}')

    def test_every_scale_and_sampling(self):
        for size in ((320, 240), (333, 251), (201, 290)):
            image = picture(size)
            for subsampling in (0, 1, 2):
                data = self.saved(image, subsampling=subsampling)
                whole = Image.open(io.BytesIO(data)).convert('RGB')
                for k in (8, 4, 2, 1):
                    with self.subTest(size=size, subsampling=subsampling, k=k):
                        got, step = self.decoded(data, k), 8 // k
                        self.assertEqual(got.size, tuple(max(1, (side * k + 7) // 8) for side in size))
                        self.close(got, whole.reduce(step) if step > 1 else whole, 5 if subsampling == 0 else 14)

    def test_grey_and_the_turns(self):
        self.close(self.decoded(self.saved(picture((160, 120), 'L')), 8), picture((160, 120), 'L'), 5)
        data = self.saved(picture((160, 96)))
        upright = self.decoded(data, 2)
        for turn, how in ((90, Image.Transpose.ROTATE_270), (180, Image.Transpose.ROTATE_180), (270, Image.Transpose.ROTATE_90)):
            self.assertEqual(self.decoded(data, 2, turn).tobytes(), upright.transpose(how).tobytes())

    def test_restart_markers(self):
        data = self.saved(picture((320, 240)), restart_marker_blocks=5)
        self.close(self.decoded(data, 2), Image.open(io.BytesIO(data)).convert('RGB').reduce(4), 8)

    def test_a_baseline_photo_is_not_its_to_read(self):
        data = io.BytesIO()
        picture((64, 64)).save(data, 'JPEG')
        self.assertIsNone(self.decoded(data.getvalue(), 1))

    def test_a_broken_file_reads_nothing_past_its_end(self):
        data = self.saved(picture((200, 150)), restart_marker_blocks=7)
        for cut in range(0, len(data), max(1, len(data) // 40)):
            self.decoded(data[:cut], 4)
        rng = random.Random(3)
        for _ in range(40):
            broken = bytearray(data)
            for _ in range(6):
                broken[rng.randrange(2, len(broken))] = rng.randrange(256)
            # A damaged head may claim a photo of 65535 pixels a side: the screen refuses that by its memory, here by the size.
            at = broken.find(b'\xff\xc2')
            if at < 0 or int.from_bytes(broken[at + 5:at + 7], 'big') > 2000 or int.from_bytes(broken[at + 7:at + 9], 'big') > 2000:
                continue
            self.decoded(bytes(broken), 2)


if __name__ == '__main__':
    unittest.main()
