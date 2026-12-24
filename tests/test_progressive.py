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
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
// program FILE K TURN OUT [WINDOW [W H]]: prints "width height bytes", writes the photo's RGB565. With a WINDOW the file is read
// through one of that many bytes, as from the card, and a baseline one is drawn too.
static size_t load(void *of, size_t at, uint8_t *window, size_t room) {
  const auto &data = *static_cast<std::vector<uint8_t> *>(of);
  std::copy_n(data.begin() + static_cast<long>(at), room, window);
  return room;
}
int main(int argc, char **argv) {
  FILE *f = std::fopen(argv[1], "rb");
  std::vector<uint8_t> data;
  for (int c; (c = std::fgetc(f)) != EOF;) data.push_back(static_cast<uint8_t>(c));
  std::fclose(f);
  auto photo = std::make_unique<photo_fit::Progressive>();
  std::vector<uint8_t> window(argc > 5 ? std::atoi(argv[5]) : 0);
  if (!(window.empty() ? photo->open(data.data(), data.size())
                       : photo->open(photo_fit::Progressive::Source{load, &data, window.data(), window.size(), data.size()}))) { std::puts("no"); return 0; }
  const int k = std::atoi(argv[2]), turn = std::atoi(argv[3]);
  std::vector<int16_t> room(photo->bytes(k) / 2);
  if (argc > 7) photo->middle(std::atoi(argv[6]), std::atoi(argv[7]));
  int w = photo->wide(k), h = photo->high(k);
  std::vector<uint16_t> out(static_cast<size_t>(w) * h);
  if (!photo->read(k, room.data(), out.data(), turn)) { std::puts("empty"); return 0; }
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

    def decoded(self, data, k, turn=0, window=None, middle=()):
        path, out = Path(self.folder.name) / 'in.jpg', Path(self.folder.name) / 'out.raw'
        path.write_bytes(data)
        out.unlink(missing_ok=True)
        done = subprocess.run([str(self.program), str(path), str(k), str(turn), str(out)] + ([str(window)] if window else []) + [str(side) for side in middle], capture_output=True, text=True)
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
    def saved(image, progressive=True, **how):
        data = io.BytesIO()
        image.save(data, 'JPEG', quality=88, progressive=progressive, **how)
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

    def test_through_a_window(self):
        """From the card in pieces: the same picture, whatever the window's size, for both kinds."""
        for progressive in (True, False):
            for how in ({'subsampling': 2}, {'subsampling': 0}, {'subsampling': 1, 'restart_marker_blocks': 5}):
                data = self.saved(picture((333, 251)), progressive, exif=b'Exif\0\0' + bytes(3000), **how)
                whole = Image.open(io.BytesIO(data)).convert('RGB')
                for k in (8, 4, 2, 1):
                    with self.subTest(progressive=progressive, k=k, **how):
                        got = self.decoded(data, k, window=8192)
                        self.close(got, whole.reduce(8 // k) if k < 8 else whole, 5 if how['subsampling'] == 0 else 14)
                        self.assertEqual(got.tobytes(), self.decoded(data, k, window=701).tobytes())
                        if progressive:
                            self.assertEqual(got.tobytes(), self.decoded(data, k).tobytes())
                for turn, how_turned in ((90, Image.Transpose.ROTATE_270), (180, Image.Transpose.ROTATE_180), (270, Image.Transpose.ROTATE_90)):
                    self.assertEqual(self.decoded(data, 2, turn, 8192).tobytes(), self.decoded(data, 2, 0, 8192).transpose(how_turned).tobytes())
        grey = self.saved(picture((161, 121), 'L'), False)
        self.close(self.decoded(grey, 4, window=8192), picture((161, 121), 'L').reduce(2), 5)

    def test_the_middle_alone(self):
        """Only what fills the place is kept: the same pixels as the whole photo has there, and less memory."""
        for progressive in (True, False):
            for subsampling in (0, 2):
                data = self.saved(picture((333, 251)), progressive, subsampling=subsampling)
                for k in (8, 2, 1):
                    for wanted in ((333, 120), (100, 251), (90, 70), (1, 1), (333, 251), (999, 999)):
                        with self.subTest(progressive=progressive, subsampling=subsampling, k=k, wanted=wanted):
                            whole = self.decoded(data, k, window=8192)
                            part = self.decoded(data, k, window=8192, middle=wanted)
                            mcu = 8 if subsampling == 0 else 16
                            x, y = (max(0, full - side) // 2 // mcu * k * mcu // 8 for full, side in zip((333, 251), wanted))
                            self.assertEqual(part.tobytes(), whole.crop((x, y, x + part.width, y + part.height)).tobytes())
                            for got, side, full in zip(part.size, wanted, (333, 251)):
                                self.assertGreaterEqual(got * 8 / k + 1, min(side, full))
                                self.assertLessEqual(got * 8 / k, min(side, full) + 2 * mcu + 8)
                            turned = self.decoded(data, k, 90, 8192, wanted)
                            self.assertEqual(turned.tobytes(), part.transpose(Image.Transpose.ROTATE_270).tobytes())

    def test_a_broken_file_reads_nothing_past_its_end(self):
        for window in (None, 701):
            for progressive in (True, False) if window else (True,):
                self.broken(self.saved(picture((200, 150)), progressive, restart_marker_blocks=7), window)
                self.broken(self.saved(picture((200, 150)), progressive), window)

    def broken(self, data, window):
        for cut in range(0, len(data), max(1, len(data) // 40)):
            self.decoded(data[:cut], 4, window=window)
        rng = random.Random(3)
        for _ in range(40):
            broken = bytearray(data)
            for _ in range(6):
                broken[rng.randrange(2, len(broken))] = rng.randrange(256)
            # A damaged head may claim a photo of 65535 pixels a side: the screen refuses that by its memory, here by the size.
            at = max(broken.find(b'\xff\xc2'), broken.find(b'\xff\xc0'))
            if at < 0 or int.from_bytes(broken[at + 5:at + 7], 'big') > 2000 or int.from_bytes(broken[at + 7:at + 9], 'big') > 2000:
                continue
            self.decoded(bytes(broken), 2, window=window)


if __name__ == '__main__':
    unittest.main()
