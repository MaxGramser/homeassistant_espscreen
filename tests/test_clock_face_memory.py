"""A clock face's drawing lists live in PSRAM (module_clock_faces.cpp, Paint).

The dots of a clock six cells wide are 1404 marks of 32 bytes. As a std::vector they asked the memory inside the chip for
64 KB in one piece, and a Waveshare 7B on 0.76.0 aborted every time its page loaded (2026-12-12). What a face draws grows
with its card, so its lists never come from inside the chip."""
import re
import unittest
from pathlib import Path

SOURCE = (Path(__file__).resolve().parents[1] / 'components/smart_display/module_clock_faces.cpp').read_text()


class ClockFaceMemory(unittest.TestCase):
    def test_what_a_face_draws_is_kept_in_psram(self):
        paint = re.search(r'\nstruct Paint \{.*?\n\};', SOURCE, re.S)[0]
        self.assertIn('roomy::List<Mark> marks;', paint)
        self.assertIn('roomy::List<Tri> tris;', paint)
        self.assertNotIn('std::vector', paint)

    def test_the_dots_take_their_room_once(self):
        dots = re.search(r'\ninline void face_dots\(.*?\n\}', SOURCE, re.S)[0]
        self.assertLess(dots.index('p.marks.reserve('), dots.index('p.dot('))


if __name__ == '__main__':
    unittest.main()
