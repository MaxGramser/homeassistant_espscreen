"""The editor's faces drawn from the firmware's own planning, compared on every board's glass: the screensaver's clock
faces (components/smart_display/module_clock_faces.cpp against web/src/model/clock-faces.ts). A card on a page has no
such port: the editor shows the firmware's own drawing of it (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own
cards").

As tests/test_editor_parity.py does for the rest of the mockup, and with its helpers: the C++ is compiled as it stands
(the pieces of a file that also draws with LVGL cut out of it, LVGL's calls answered by a few lines here), the
TypeScript is run by vite-node with the editor's config, and the two answer the same questions. The firmware is the
truth: a difference is fixed in the TypeScript. Run with EDITOR_PARITY=1 after `cd web && npm ci`, as tools/check.sh does.
"""
import datetime
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_editor_parity import ROOT, SHAPES, WEB, build_and_run, compiler, node  # noqa: E402

FACES_CPP = ROOT / 'components/smart_display/module_clock_faces.cpp'


def piece(pattern, text, what, where):
    """A piece of a firmware file as it stands; a firmware that moved it fails here, saying what to update."""
    found = re.search(pattern, text, re.S | re.M)
    if not found:
        raise AssertionError(f'{where}: {what} not found; update tests/test_editor_parity_faces.py to where it went')
    return found.group(0)


def swap(text, old, new, where):
    """One line of a cut piece made to report what it decides; it must be there exactly once."""
    if text.count(old) != 1:
        raise AssertionError(f'{where}: `{old}` is not in it once; update tests/test_editor_parity_faces.py to what it says now')
    return text.replace(old, new)


def run_model(imports, body, data, tmp, env=None):
    """`body` with `imports` (lines of TypeScript naming web/src/model/<module>), run by vite-node with the editor's
    config; DATA is `data`, and the last line it prints comes back as JSON."""
    model = WEB / 'src/model'
    (Path(tmp) / 'data.json').write_text(json.dumps(data))
    script = Path(tmp) / 'faces.ts'
    script.write_text('import { readFileSync } from "node:fs";\n' + imports.replace('@MODEL@', str(model)) +
                      f'\nconst DATA = JSON.parse(readFileSync("{Path(tmp) / "data.json"}", "utf8"));\n{body}\n')
    out = subprocess.run([str(node()), '--config', 'vitest.config.ts', str(script)], cwd=WEB, check=True, capture_output=True,
                         text=True, env={**os.environ, **(env or {})}).stdout
    return json.loads(out.strip().splitlines()[-1])


def glasses():
    """Every board's glass once, lying down and standing up, with the density and look that size its millimetres."""
    seen, out = set(), []
    for key, _, shape in SHAPES:
        ident = (shape['width'], shape['height'], shape.get('dpi') or 0, shape.get('look') or 'standard')
        if ident not in seen:
            seen.add(ident)
            out.append((key, *ident))
    return out


# Moments of the clock: a new year, the minute before a new ten minutes and that ten minutes, a leap day, the last
# minute of a year, and midnight's first hour in summer time (a day counted from a date in winter is an hour short).
MOMENTS = [(2026, 1, 1, 0, 0), (2026, 3, 29, 0, 30), (2026, 7, 1, 0, 30), (2026, 10, 16, 10, 9), (2026, 10, 16, 10, 10),
           (2026, 10, 25, 2, 41), (2026, 12, 31, 23, 59), (2028, 2, 29, 13, 47), (2027, 6, 21, 18, 3)]


class ClockFaces(unittest.TestCase):
    """The screensaver's clock faces (module clock_faces, docs/SCREENSAVER.md): the colours of each look (clock_faces::ink,
    theme::clock and theme::bauhaus), where Glass's ring leaves the glass along every tick (ring_edge), and Bauhaus at a
    moment: its grid of squares, each one's colours, shape and turn of that shape, and where its clock stands and how
    large (bauhaus), also without its minute hand, when a face is drawn for the ten minutes it stands for (stood, with
    the step of still_glass.h). twelveFits is the editor's own offer (the firmware draws twelve numerals wherever it is asked),
    so it has nothing here to be held to."""

    CPP = r'''#define THEME_TEST
#include "components/smart_display/roomy.h"
#include "components/smart_display/still_glass.h"
#include "components/smart_display/theme.h"
#include "components/smart_display/ui_scale.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
// What LVGL and the rest of the component answer to the cut pieces: a box records itself, a painter paints nowhere.
struct lv_obj_t { int id; };
static const int LV_RADIUS_CIRCLE = 0x7FFF;
static const unsigned char LV_OPA_COVER = 255;  // a mark's strength in struct Paint
namespace theme { inline uint32_t rgb(uint32_t v) { return v; } }
namespace screen_motion { inline bool still() { return false; } }
namespace esphome { struct ESPTime { int hour = 0, minute = 0, second = 0, day_of_year = 1; bool is_valid() const { return true; } }; }
struct SaverFace { bool seconds = true, minute_hand = true; bool hour_alone() const { return !minute_hand; } };
struct Square { int x, y, w, h; uint32_t ground, fig; int shape, extra; };
static std::vector<Square> squares;
static std::vector<lv_obj_t *> made;
static lv_obj_t stage_obj{0};
static bool clock_placed = false;
static float clock_x = 0, clock_y = 0, clock_r = 0;
inline void lv_obj_set_style_bg_color(lv_obj_t *, uint32_t, int) {}
inline void lv_obj_set_style_border_width(lv_obj_t *, int, int) {}
inline void lv_obj_set_style_border_color(lv_obj_t *, uint32_t, int) {}
namespace runtime_tiles { namespace clock_faces {
struct Ink : theme::ClockTones { bool dark = false; };
@PI@
@PAINT@
inline Paint &painter(lv_obj_t *, lv_obj_t **made = nullptr) { static Paint p; p.marks.clear(); if (made) *made = nullptr; return p; }
inline lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius = 0) {
  auto *o = new lv_obj_t{static_cast<int>(made.size()) + 1};
  made.push_back(o);
  if (clock_placed) return o;
  if (parent == &stage_obj) squares.push_back({x, y, w, h, color, 0, -1, 0});
  else squares.back().fig = color;
  return o;
}
inline int shape_of(int s) { squares.back().shape = s; return s; }
inline int extra_of(int e) { squares.back().extra = e; return e; }
inline void clock_at(float x, float y, float r) { clock_placed = true; clock_x = x; clock_y = y; clock_r = r; }
@STOOD@
@ANGLES@
@HANDS@
@SECOND_MARKS@
struct Paint;
inline void keep_hands(lv_obj_t *, Paint &, const Hands &, const esphome::ESPTime &) {}
@MIX32@
@BAUHAUS@
@CORNER@
@SDF@
@EDGE@
}}
using namespace runtime_tiles::clock_faces;
struct Glass { int w, h, dpi; const char *look; };
static const Glass GLASSES[] = {
@GLASSES@
};
static const int MOMENTS[][4] = {
@MOMENTS@
};
int main() {
  for (int dark = 0; dark < 2; ++dark) {
    const auto k = theme::clock(dark);
    const auto b = theme::bauhaus(dark);
    std::printf("ink %u %u %u %u %u %u %u %u %u\n", k.face, k.ink, k.soft, k.tick, k.minor, k.hand, k.edge, k.accent, k.raised);
    std::printf("tones %u %u %u\n", b.face, b.hand, b.mark);
  }
  for (const auto &g : GLASSES) {
    ui::configure(g.dpi, g.look);
    const int S = std::min(g.w, g.h);
    // Glass's ring as glass() puts it: inside the glass by a margin, the ticks leaving it along their rays.
    const float m = std::max<float>(ui::mm(2), S * 0.03f), hx = g.w / 2.f - m, hy = g.h / 2.f - m;
    std::printf("edge %.4f %.4f", hx, hy);
    for (int i = 0; i < 60; ++i) std::printf(" %.4f", ring_edge(i * PI / 30, hx, hy, GLASS_CORNER));
    std::printf("\n");
    for (const auto &at : MOMENTS) for (int dark = 0; dark < 2; ++dark) {
      squares.clear(); clock_placed = false;
      esphome::ESPTime now; now.day_of_year = at[0]; now.hour = at[1]; now.minute = at[2]; now.second = at[3];
      SaverFace f; Ink k; k.dark = dark;
      bauhaus(&stage_obj, f, k, g.w, g.h, now);
      std::printf("bauhaus");
      for (const auto &q : squares) std::printf(" %d,%d,%d,%d,%u,%u,%d,%d", q.x, q.y, q.w, q.h, q.ground, q.fig, q.shape, q.extra);
      std::printf(" | %.3f %.3f %.3f\n", clock_x, clock_y, clock_r);
    }
    // Without its minute hand: the face as draw() hands it the time, the step of ten minutes it stands for.
    for (const auto &at : MOMENTS) {
      squares.clear(); clock_placed = false;
      esphome::ESPTime now; now.day_of_year = at[0]; now.hour = at[1]; now.minute = at[2]; now.second = at[3];
      SaverFace f; f.minute_hand = false; Ink k;
      const esphome::ESPTime then = stood(f, now);
      bauhaus(&stage_obj, f, k, g.w, g.h, then);
      std::printf("stood %d", then.minute);
      for (const auto &q : squares) std::printf(" %d,%d,%d,%d,%u,%u,%d,%d", q.x, q.y, q.w, q.h, q.ground, q.fig, q.shape, q.extra);
      std::printf(" | %.3f %.3f %.3f\n", clock_x, clock_y, clock_r);
    }
  }
}
'''

    TS = '''
const int = (hex: string) => parseInt(hex.slice(1), 16);
const ink = [false, true].map((dark) => { const k = faceInk(dark); return [k.face, k.ink, k.soft, k.tick, k.minor, k.hand, k.edge, k.accent, k.raised].map(int).join(" "); });
const edges = DATA.glasses.map((g: number[]) => {
  const [hx, hy] = [g[2], g[3]];
  return Array.from({ length: 60 }, (_, i) => ringEdge((i * Math.PI) / 30, hx, hy));
});
const art = DATA.glasses.map((g: number[]) => DATA.moments.map((m: number[]) => [false, true].map((dark) => {
  const a = bauhaus(g[0], g[1], new Date(m[0], m[1] - 1, m[2], m[3], m[4]), dark);
  return { squares: a.squares.map((q) => [q.x, q.y, q.w, q.h, int(q.ground), int(q.fig), q.shape, q.extra].join(",")).join(" "),
    clock: [a.cx, a.cy, a.r], tones: [int(a.dial), int(a.hand), int(a.red)].join(" ") };
})));
const still = DATA.glasses.map((g: number[]) => DATA.moments.map((m: number[]) => {
  const then = stood(new Date(m[0], m[1] - 1, m[2], m[3], m[4], 40), false);
  const a = bauhaus(g[0], g[1], then, false);
  return { minute: then.getMinutes(), seconds: then.getSeconds(), clock: [a.cx, a.cy, a.r],
    squares: a.squares.map((q) => [q.x, q.y, q.w, q.h, int(q.ground), int(q.fig), q.shape, q.extra].join(",")).join(" ") };
}));
console.log(JSON.stringify({ ink, edges, art, still, step: CLOCK_STEP_MINUTES }));'''

    @classmethod
    def setUpClass(cls):
        compiler(), node()
        text, where = FACES_CPP.read_text(), 'module_clock_faces.cpp'
        bauhaus = piece(r'^inline void bauhaus\(.*?^\}', text, 'bauhaus()', where)
        bauhaus = swap(bauhaus, 'switch (next() % 5) {', 'switch (shape_of(next() % 5)) {', where)
        bauhaus = swap(bauhaus, 'const int q = next() % 4;', 'const int q = extra_of(next() % 4);', where)
        bauhaus = swap(bauhaus, 'const bool up = next() & 1;', 'const bool up = extra_of(next() & 1);', where)
        clock = piece(r'^  const float cx = W / 2\.f, .*?;', bauhaus, "the clock's place in bauhaus()", where)
        bauhaus = swap(bauhaus, clock, clock + ' clock_at(cx, cy, R);', where)
        parts = {
            'PI': piece(r'^constexpr float PI = .*?;$', text, 'PI', where),
            'STOOD': piece(r'^inline esphome::ESPTime stood\(.*?^\}', text, 'stood()', where),
            'PAINT': piece(r'^struct Paint \{.*?^\};', text, 'struct Paint', where),
            'ANGLES': '\n'.join(piece(rf'^inline float {name}\(.*?$', text, name, where)
                                for name in ('hour_angle', 'minute_angle', 'second_angle')),
            'HANDS': piece(r'^struct Hands \{.*?\};$', text, 'struct Hands', where),
            'SECOND_MARKS': piece(r'^inline void second_marks\(.*?^\}', text, 'second_marks()', where),
            'MIX32': piece(r'^inline uint32_t mix32\(.*?$', text, 'mix32()', where),
            'BAUHAUS': bauhaus,
            'CORNER': piece(r'^constexpr float GLASS_CORNER = .*?;$', text, 'GLASS_CORNER', where),
            'SDF': piece(r'^inline float rect_sdf\(.*?^\}', text, 'rect_sdf()', where),
            'EDGE': piece(r'^inline float ring_edge\(.*?^\}', text, 'ring_edge()', where),
        }
        cls.glasses = glasses()
        moments = [(datetime.date(y, m, d).timetuple().tm_yday, hour, minute, 0) for y, m, d, hour, minute in MOMENTS]
        source = cls.CPP
        for name, value in parts.items():
            source = source.replace(f'@{name}@', value)
        source = (source.replace('@GLASSES@', ',\n'.join('{%d, %d, %d, %s}' % (w, h, dpi, json.dumps(look)) for _, w, h, dpi, look in cls.glasses))
                  .replace('@MOMENTS@', ',\n'.join('{%d, %d, %d, %d}' % m for m in moments)))
        with tempfile.TemporaryDirectory() as tmp:
            cls.cpp = build_and_run(source, tmp).splitlines()
            edges = [line.split() for line in cls.cpp if line.startswith('edge ')]
            data = {'glasses': [[w, h, float(e[1]), float(e[2])] for (_, w, h, _, _), e in zip(cls.glasses, edges)],
                    'moments': MOMENTS}
            # In a zone with summer time, where a day of the year counted from a date in winter is an hour short.
            cls.ts = run_model('import { CLOCK_STEP_MINUTES, bauhaus, faceInk, ringEdge, stood } from "@MODEL@/clock-faces";', cls.TS, data, tmp,
                               {'TZ': 'Europe/Amsterdam'})

    def lines(self, tag):
        return [line[len(tag) + 1:] for line in self.cpp if line.startswith(tag + ' ')]

    def test_the_colours_of_each_look_are_the_themes(self):
        self.assertEqual(self.ts['ink'], self.lines('ink'), 'faceInk is not theme::clock (light, dark)')

    def test_glass_s_ring_leaves_the_glass_where_ring_edge_says(self):
        for (key, w, h, _, _), fw, ts in zip(self.glasses, self.lines('edge'), self.ts['edges']):
            theirs = [float(v) for v in fw.split()[2:]]
            self.assertEqual(len(theirs), len(ts))
            wrong = [(i, round(a, 3), b) for i, (a, b) in enumerate(zip(ts, theirs)) if abs(a - b) > 0.01]
            self.assertEqual(wrong[:3], [], f'{key} {w}x{h}: ringEdge is not ring_edge at these ticks')

    def test_bauhaus_is_the_firmwares_composition_and_clock(self):
        fw = self.lines('bauhaus')
        cases = [(g, m, dark) for g in self.glasses for m in MOMENTS for dark in (False, True)]
        ts = [look for per_glass in self.ts['art'] for per_moment in per_glass for look in per_moment]
        self.assertEqual(len(fw), len(cases))
        self.assertEqual(len(ts), len(cases))
        tones = self.lines('tones')
        for (glass, moment, dark), theirs, mine in zip(cases, fw, ts):
            where = f'{glass[0]} {glass[1]}x{glass[2]} at {moment}{" dark" if dark else ""}'
            squares, clock = theirs.split(' | ')
            self.assertEqual(mine['squares'], squares, f'{where}: the squares (x,y,w,h,ground,figure,shape,turn)')
            for a, b, part in zip(mine['clock'], map(float, clock.split()), ('x', 'y', 'radius')):
                self.assertAlmostEqual(a, b, delta=0.01, msg=f"{where}: the clock's {part}")
            self.assertEqual(mine['tones'], tones[int(dark)], f'{where}: the dial, the hands and the marks')


    def test_a_face_without_its_minute_hand_is_drawn_for_its_step_of_ten_minutes(self):
        step = int(re.search(r'CLOCK_STEP_MINUTES = (\d+);', (ROOT / 'components/smart_display/still_glass.h').read_text()).group(1))
        self.assertEqual(self.ts['step'], step, 'CLOCK_STEP_MINUTES is not still_glass.h\'s')
        fw = self.lines('stood')
        cases = [(g, m) for g in self.glasses for m in MOMENTS]
        ts = [at for per_glass in self.ts['still'] for at in per_glass]
        self.assertEqual((len(fw), len(ts)), (len(cases), len(cases)))
        for (glass, moment), theirs, mine in zip(cases, fw, ts):
            where = f'{glass[0]} {glass[1]}x{glass[2]} at {moment} without the minute hand'
            head, clock = theirs.split(' | ')
            minute, _, squares = head.partition(' ')
            self.assertEqual((mine['minute'], mine['seconds']), (int(minute), 0), f'{where}: the minute it is drawn for')
            self.assertEqual(mine['minute'], moment[4] - moment[4] % step, where)
            self.assertEqual(mine['squares'], squares, f'{where}: the squares')
            for a, b, part in zip(mine['clock'], map(float, clock.split()), ('x', 'y', 'radius')):
                self.assertAlmostEqual(a, b, delta=0.01, msg=f"{where}: the clock's {part}")


# What a meter's tile writes: the number, its unit, the two together, the name, the icon, the range's ends and the span,
# whether it is a percentage and has a day of history. Digits, a word the setpoint's digits lack, a long name, a minus.
METER_DATA = [('21,5', '°C', '21,5 °C', 'Living room', 'thermometer', '16', '26', 0, 1, 10.0),
              ('1184', 'ppm', '1184 ppm', 'Office CO2', 'gauge', '400', '1600', 0, 0, 1200.0),
              ('64', '%', '64 %', 'Battery', 'gauge', '0', '100', 1, 1, 100.0),
              ('Unavailable', '', 'Unavailable', 'Garage door sensor battery level', 'gauge', '0', '100', 0, 0, 100.0),
              ('3 h 12 min', '', '3 h 12 min', 'Dishwasher', 'thermometer', '0', '7,5', 0, 1, 7.5),
              ('-12,3', '°C', '-12,3 °C', 'Freezer', 'thermometer', '-20', '40', 0, 0, 60.0),
              ('2350', 'W', '2350 W', 'Power', 'gauge', '0', '3000', 0, 1, 3000.0)]
STYLES = ('ring', 'tape', 'bar')
