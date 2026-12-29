"""The numbers the editor still works out itself are the firmware's, ported by hand, and kept the same here.

A card on a page is not among them: the editor shows the firmware's own drawing of every card (docs/EMULATOR_ARCHITECTURE.md,
"The page editor's own cards"). What is left is what the editor needs before or beside that drawing: ui::px and the look
(ui_scale.h) and the room LVGL's grid gives a card (for the library's samples and a section's size) in
web/src/model/ui-scale.ts, which items fit in the top bar (header_bar.h and the look's fonts) in topbar.ts, a tile's
size (page_protocol.h, core/grid.py) in sizes.ts, an entity's colour (Tile::active, tile_controls::accent) in tile-palette.ts,
a section's header (module_sections.h) in sections.ts, a light's presets in light-presets.ts, and what a tap does
(tile_controls::tap_route) in layout.ts's ACTS_ON_TAP and SWITCHES_ON_TAP.
The editor does not read these numbers from the firmware; this test keeps the two the same, the way
tests/test_alert_layout.py does for the alert: it compiles the real C++ headers, runs the real TypeScript through vite-node,
and compares every number on every board's glass, lying down and standing up. Where the firmware decides with LVGL's
own grid (a card's width, the height of a cell), the WebAssembly build of runtime_tiles.h answers (web/wasm).

The firmware is the truth: a difference is fixed in the TypeScript.
"""
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import core  # noqa: E402
import header_bar  # noqa: E402
import profiles  # noqa: E402

WEB = ROOT / 'web'
VITE_NODE = WEB / 'node_modules/.bin/vite-node'
WASM = WEB / 'src/wasm/firmware_preview.wasm'


def need(found, what):
    """A tool the test needs: skipped without it on a laptop, a failure in CI, where a skip would prove nothing."""
    if found:
        return found
    if os.environ.get('CI'):
        raise AssertionError(f'{what} is missing, and CI must run the editor parity test')
    raise unittest.SkipTest(f'{what} is missing')


def compiler():
    return need(shutil.which(os.environ.get('CXX', 'clang++')) or shutil.which('g++'), 'a C++ compiler')


def node():
    """vite-node from web/node_modules. Without them the test waits for them: tools/check.sh runs the Python tests before
    its npm ci, and this test again after it with EDITOR_PARITY set, where they must be there (CI included)."""
    need(shutil.which('node'), 'node')
    if VITE_NODE.exists():
        return VITE_NODE
    if os.environ.get('EDITOR_PARITY'):
        raise AssertionError('web/node_modules is missing: cd web && npm ci')
    raise unittest.SkipTest('web/node_modules is missing (cd web && npm ci); tools/check.sh runs this test after its npm ci')


def shapes():
    """Every board's shape as the add-on hands it to the editor (core.board_shape), lying down and standing up; one of
    each distinct glass, grid, density, look, fonts and spacing."""
    seen, out = set(), []
    for key, board in core.SHAPES.items():
        if '/' in key:
            continue
        for way in board['orientations']:
            shape = core.board_shape(board, way)
            ident = json.dumps({k: shape.get(k) for k in ('width', 'height', 'columns', 'rows', 'dpi', 'look', 'fonts', 'spacing', 'form')},
                               sort_keys=True)
            if ident not in seen:
                seen.add(ident)
                out.append((f'{key}-{way}', key, shape))
    return out


SHAPES = shapes()
PX = list(range(-40, 1301))


def build_and_run(source, tmp):
    path = Path(tmp) / 'parity.cpp'
    path.write_text(source)
    binary = Path(tmp) / 'parity'
    subprocess.run([compiler(), '-std=c++17', f'-I{ROOT}', f'-I{ROOT / "tests"}', str(path), '-o', str(binary)], check=True)
    return subprocess.run([str(binary)], check=True, capture_output=True, text=True).stdout


def run_ts(body, data, tmp):
    """`body` with the editor's model modules imported, run by vite-node with the editor's own config (its virtual
    modules: the firmware's theme, the texts); `data` is DATA there, and what it prints comes back as JSON."""
    model = WEB / 'src/model'
    (Path(tmp) / 'data.json').write_text(json.dumps(data))
    script = Path(tmp) / 'parity.ts'
    script.write_text(f'''import {{ readFileSync }} from "node:fs";
import {{ cardContent, uiScale }} from "{model / 'ui-scale'}";
import {{ barGaps, barLayout, barMetricsFor }} from "{model / 'topbar'}";
import {{ sizeColumns, sizeFor, sizeRows, sizesOn, spanOf, spanOffered }} from "{model / 'sizes'}";
import {{ accent, tileActive }} from "{model / 'tile-palette'}";
import {{ ACTS_ON_TAP, SWITCHES_ON_TAP }} from "{model / 'layout'}";
import {{ hsRgb, kelvinRgb, levelShown, luminosity, shows }} from "{model / 'light-presets'}";
import {{ insideMargins, sectionMetrics }} from "{model / 'sections'}";
const DATA = JSON.parse(readFileSync("{Path(tmp) / 'data.json'}", "utf8"));
{body}
''')
    out = subprocess.run([str(node()), '--config', 'vitest.config.ts', str(script)], cwd=WEB, check=True, capture_output=True,
                         text=True).stdout
    return json.loads(out.strip().splitlines()[-1])


def cpp_strings(values):
    return ', '.join(json.dumps(v) for v in values)


class Sizes(unittest.TestCase):
    """ui::px and the look, on every board's glass."""

    @classmethod
    def setUpClass(cls):
        compiler(), node()
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts('''
console.log(JSON.stringify(DATA.shapes.map((shape: any) => {
  const { px, compact } = uiScale(shape);
  return { px: DATA.px.map(px), compact };
})));''', {'shapes': [s for _, _, s in SHAPES], 'px': PX}, tmp)
            looks = ',\n'.join(f'  {{{shape["dpi"]}, "{shape["look"]}", {shape["width"]}, {shape["height"]}}}' for _, _, shape in SHAPES)
            cls.cpp = build_and_run(f'''#include "components/smart_display/ui_scale.h"
#include <cstdio>
struct Look {{ int dpi; const char *look; int w, h; }};
static const Look LOOKS[] = {{
{looks}
}};
static const int PX[] = {{{', '.join(map(str, PX))}}};
int main() {{
  for (const auto &l : LOOKS) {{
    ui::configure(l.dpi, l.look, l.w, l.h);
    std::printf("%d", ui::large() ? 1 : 0);
    for (int n : PX) std::printf(" %d", ui::px(n));
    std::printf("\\n");
  }}
}}
''', tmp)

    def test_px_and_the_look_are_ui_scale(self):
        firmware = [[int(v) for v in line.split()] for line in self.cpp.splitlines()]
        self.assertEqual(len(firmware), len(SHAPES))
        for (key, _, shape), (large, *px), ts in zip(SHAPES, firmware, self.ts):
            self.assertEqual(ts['px'], px, f'{key}: uiScale().px is not ui::px')
            self.assertEqual(ts['compact'], not large, f'{key}: uiScale().compact is not the look ui::large() says')


class Grid(unittest.TestCase):
    """What LVGL's grid makes of a card, from the WebAssembly build: the room the editor gives a card (the library's
    samples, a section's size) is the grid's."""

    @classmethod
    def setUpClass(cls):
        need(shutil.which('node'), 'node')
        need(WASM if WASM.exists() else None, 'web/src/wasm/firmware_preview.wasm')
        screens = []
        for key, _, shape in SHAPES:
            tiles = lambda size: [{'entity': 'switch.parity', 'name': 'Lamp', 'state': 'on', 'a': {}, 'slot': 0,
                                   'o': core.screen_options({'entity': 'switch.parity', 'options': {'size': size}}, {}, 'on') or {}}]
            sizes = ['single', 'full'] + (['wide'] if shape['columns'] >= 2 else [])
            screens.append({'key': key, 'width': shape['width'], 'height': shape['height'], 'columns': shape['columns'],
                            'rows': shape['rows'], 'dpi': shape['dpi'], 'board': shape['board'], 'form': shape.get('form'),
                            'layouts': [{'key': size, 'tiles': tiles(size)} for size in sizes]})
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'screens.json'
            path.write_text(json.dumps(screens))
            out = subprocess.run(['node', str(WEB / 'wasm/layout_audit.mjs'), str(path)], check=True, capture_output=True, text=True).stdout
        cls.cards = {}
        for report in json.loads(out):
            if 'error' in report:
                raise AssertionError(f"{report['screen']}: {report['error']}")
            objects = {o['id']: o for o in report['objects']}
            box = objects[report['cards'][0]['object']]
            cls.cards[(report['screen'], report['layout'])] = (box['x2'] - box['x1'] + 1, box['y2'] - box['y1'] + 1)
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts('''
console.log(JSON.stringify(DATA.shapes.map((shape: any) => ({
  content: Array.from({ length: shape.columns }, (_, i) => cardContent(shape, shape.columns, i + 1)),
  last: cardContent(shape, shape.columns, 1, shape.columns - 1) }))));''',
                            {'shapes': [s for _, _, s in SHAPES]}, tmp)

    def test_a_cards_room_is_its_cells(self):
        for (key, _, shape), ts in zip(SHAPES, self.ts):
            edges = 2 * shape['spacing']['tile_pad'] + 2   # the card's padding and its border of one pixel
            columns = shape['columns']
            # The cards LVGL's grid lays out: one cell, a wide card of two and the whole page (cardContent).
            self.assertEqual(ts['content'][0] + edges, self.cards[(key, 'single')][0], f'{key}: cardContent of one cell')
            if columns >= 2:
                self.assertEqual(ts['content'][1] + edges, self.cards[(key, 'wide')][0], f'{key}: cardContent of a wide card')
            full = self.cards[(key, 'full')][0]
            self.assertEqual(ts['content'][-1] + edges, full, f'{key}: cardContent of the whole page')


class Sections(unittest.TestCase):
    """The room a section takes from the tiles in it (docs/PAGES.md "Sections"): the firmware works its header out from
    its fonts as it runs (module_sections.h header, title_top, inset), tools/generate_board_shapes.py works the same out
    with Pillow for boards.json, and the editor draws from that (model/sections.ts sectionMetrics, insideMargins). Here
    the firmware preview lays a card out in a section on every board shape that draws sections, and the editor's
    numbers must put the card on the same pixels."""

    @classmethod
    def setUpClass(cls):
        need(shutil.which('node'), 'node')
        need(WASM if WASM.exists() else None, 'web/src/wasm/firmware_preview.wasm')
        cls.shapes = [(key, board, shape) for key, board, shape in SHAPES
                      if 'sections' in core.SHAPES[board].get('modules', ()) and shape['columns'] >= 2]
        tile = [{'entity': 'switch.parity', 'name': 'Lamp', 'state': 'on', 'a': {}, 'slot': 0,
                 'o': core.screen_options({'entity': 'switch.parity', 'options': {}}, {}, 'on') or {}}]
        screens = []
        for key, _, shape in cls.shapes:
            # The same card loose, in a section of one row, and in the first row of a section of two.
            layouts = [{'key': 'loose', 'tiles': tile}, {'key': 'rows1', 'tiles': tile, 'sections': [[0, 0, 2, 1, '', 'Lights', '', 0]]}]
            if shape['rows'] >= 2:
                layouts.append({'key': 'rows2', 'tiles': tile, 'sections': [[0, 0, 2, 2, '', 'Lights', '', 0]]})
            screens.append({'key': key, 'width': shape['width'], 'height': shape['height'], 'columns': shape['columns'],
                            'rows': shape['rows'], 'dpi': shape['dpi'], 'board': shape['board'], 'form': shape.get('form'), 'layouts': layouts})
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'screens.json'
            path.write_text(json.dumps(screens))
            out = subprocess.run(['node', str(WEB / 'wasm/layout_audit.mjs'), str(path)], check=True, capture_output=True, text=True).stdout
        cls.cards = {}
        for report in json.loads(out):
            if 'error' in report:
                raise AssertionError(f"{report['screen']}: {report['error']}")
            objects = {o['id']: o for o in report['objects']}
            box = objects[report['cards'][0]['object']]
            cls.cards[(report['screen'], report['layout'])] = (box['x1'], box['y1'], box['x2'], box['y2'])
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts('''
console.log(JSON.stringify(DATA.shapes.map((shape: any) => {
  const m = sectionMetrics(shape);
  return { left: m.pad, rows1: insideMargins(m, 1, 0, 0), rows2: insideMargins(m, 2, 0, 0) };
})));''', {'shapes': [shape for _, _, shape in cls.shapes]}, tmp)

    def test_every_board_that_draws_sections_is_here(self):
        self.assertGreater(len(self.shapes), 10)
        for key, board, shape in self.shapes:
            self.assertIn('section', shape, f'{key}: boards.json has no section numbers for it, so the editor would guess')

    def test_a_card_in_a_section_stands_where_the_firmware_puts_it(self):
        for (key, _, shape), ts in zip(self.shapes, self.ts):
            loose = self.cards[(key, 'loose')]
            for rows in ('rows1', 'rows2'):
                if (key, rows) not in self.cards:
                    continue
                x1, y1, _, y2 = self.cards[(key, rows)]
                # The card's left edge moves in by the section's padding, its top down by the room above it (the header
                # for the first row), and its bottom by the room below it, which is negative where a later row gives
                # some of its own (insideMargins shares the header evenly over the section's rows).
                with self.subTest(shape=key, section=rows):
                    self.assertEqual((x1 - loose[0], y1 - loose[1], loose[3] - y2), (ts['left'], ts[rows]['top'], ts[rows]['bottom']),
                                     f'{key} {rows}: the padding at the section\'s side, the room above the card (its header) '
                                     'and the room below it: the firmware preview first, the editor second')

class TopBar(unittest.TestCase):
    """The top bar: the look's fonts and margin scaled to each board as the build scales them, the gaps, and which items
    fit beside the name (header_bar.h)."""

    @classmethod
    def setUpClass(cls):
        compiler(), node()
        cls.boards = [(f'{key}-{way}', key, core.board_shape(board, way)) for key, board in core.SHAPES.items() if '/' not in key
                      for way in board['orientations']]
        cls.values = {board: profiles.board_values(board) for board in dict.fromkeys(board for _, board, _ in cls.boards)}
        texts = ['21.5 °C', 'Away', '7:12 PM', 'Sa 19 Sep', '1,249 W', 'A long text that runs on', '5 min ago', '']
        scenarios = []
        for i, (key, _, shape) in enumerate(cls.boards):
            for n in range(0, 7):
                for start in range(0, len(texts), 3):
                    items = [{'text': texts[(start + k) % len(texts)], 'icon': 'F0599' if (start + k) % 2 else None,
                              'shown': (start + k) % 5 != 4} for k in range(n)]
                    for name in ('Hall', 'The living room downstairs by the window'):
                        for home in (False, True):
                            scenarios.append({'shape': i, 'items': items, 'name': name, 'home': home})
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts('''
// A canvas that measures in whole pixels, so the C++ gets the same integer widths the mockup placed by.
const context = { font: "", measureText(text: string) {
  const size = Number(/(\\d+(?:\\.\\d+)?)px/.exec(this.font)?.[1] || 14), advance = [...text].length * Math.round(size * 0.6);
  return { width: advance, actualBoundingBoxLeft: 0, actualBoundingBoxRight: advance, actualBoundingBoxAscent: Math.round(size * 0.72),
           actualBoundingBoxDescent: 0 };
} };
(globalThis as any).document = { createElement: () => ({ getContext: () => context }) };
const metrics = DATA.shapes.map((shape: any) => barMetricsFor(shape));
const gaps = Array.from({ length: 121 }, (_, cap) => barGaps(cap));
const places = DATA.scenarios.map((s: any) => {
  const views = s.items.map((item: any) => ({ text: item.text || undefined, icon: item.icon, shown: item.shown }));
  const items = s.items.map((_: any, i: number) => ({ type: "text", id: String(i) }));
  const bar = barLayout(items, metrics[s.shape], s.name, (item: any) => views[Number(item.id)], s.home);
  const shown = bar.parts.filter((p) => p.shown);
  return { widths: shown.map((p) => p.width), cap: bar.cap, width: metrics[s.shape].width - bar.homeShift, natural: bar.natural,
           shift: bar.homeShift, first: bar.dropped.size, xs: bar.placed.map((p) => p.x), room: bar.nameRoom };
});
console.log(JSON.stringify({ metrics, gaps, places }));''', {'shapes': [s for _, _, s in cls.boards], 'scenarios': scenarios}, tmp)
            rows = ',\n'.join(f'  {{{p["cap"]}, {p["width"]}, {p["natural"]}, {len(p["widths"])}, {{{", ".join(map(str, p["widths"])) or "0"}}}}}'
                              for p in cls.ts['places'])
            frames = []
            for _, board, shape in cls.boards:
                values = cls.values[board]
                frames.append('{' + ', '.join(map(str, (shape['width'], shape['height'], int(values['GRID_MARGIN']),
                                                        int(values['PAGE_BAR_H'])))) + '}')
            cls.cpp = build_and_run(f'''#include "screen_text_en.h"
#include "components/smart_display/header_bar.h"
#include "components/smart_display/display_shape.h"
#include <cstdio>
struct Case {{ int cap, width, natural; size_t count; int widths[6]; }};
static const Case CASES[] = {{
{rows}
}};
struct Frame {{ int width, height, edge, page_bar; }};
static const Frame FRAMES[] = {{{', '.join(frames)}}};
int main() {{
  for (const auto &f : FRAMES) {{
    const int edge = f.edge ? f.edge : 8, touch = std::max(f.page_bar, edge * 4), line = std::max(16, f.page_bar / 2);
    const auto frame = display_shape::home(f.width, f.height, edge, touch, line, line, edge, edge);
    std::printf("inset %d\\n", frame.grid.x + f.edge);
  }}
  for (int cap = 0; cap <= 120; ++cap) {{ const auto g = header_bar::gaps(cap); std::printf("gaps %d %d %d\\n", g.icon, g.item, g.name); }}
  for (const auto &c : CASES) {{
    const auto p = header_bar::place(c.widths, c.count, header_bar::gaps(c.cap), c.width, c.natural);
    std::printf("place %zu %d", p.first, p.name_room);
    for (size_t i = p.first; i < c.count; ++i) std::printf(" %d", p.x[i]);
    std::printf("\\n");
  }}
}}
''', tmp)

    def test_the_bar_is_the_looks_fonts_at_the_boards_density(self):
        # barMetricsFor scales the look's sizes by the density in the editor; the build works each board's own out in
        # packages/looks/ from DISPLAY_DPI (FONT_HEADLINE_SIZE, FONT_SUBLABEL_BIG_SIZE, FONT_ICON_MINI_SIZE, HEADER_INSET,
        # and the Tessera mark at 17/24 of FONT_ICON_HOME_SIZE, as packages/core.yaml resizes it).
        round_insets = [int(line.split()[1]) for line in self.cpp.splitlines() if line.startswith('inset ')]
        self.assertEqual(len(round_insets), len(self.boards))
        for (key, board, shape), bar, round_inset in zip(self.boards, self.ts['metrics'], round_insets):
            v = self.values[board]
            inset = round_inset if shape.get('form') == 'round' else int(v['HEADER_INSET'])
            wanted = {'name': int(v['FONT_HEADLINE_SIZE']), 'text': int(v['FONT_SUBLABEL_BIG_SIZE']), 'icon': int(v['FONT_ICON_MINI_SIZE']),
                      'inset': inset, 'mark': round(int(v['FONT_ICON_HOME_SIZE']) * 17 / 24), 'width': shape['width'] - 2 * inset}
            self.assertEqual({k: bar[k] for k in wanted}, wanted, key)

    def test_the_gaps_are_header_bar_gaps(self):
        firmware = [[int(v) for v in line.split()[1:]] for line in self.cpp.splitlines() if line.startswith('gaps ')]
        self.assertEqual([[g['icon'], g['item'], g['name']] for g in self.ts['gaps']], firmware)

    def test_the_items_that_fit_are_header_bar_place(self):
        firmware = [[int(v) for v in line.split()[1:]] for line in self.cpp.splitlines() if line.startswith('place ')]
        self.assertEqual(len(firmware), len(self.ts['places']))
        for mine, (first, room, *xs) in zip(self.ts['places'], firmware):
            # The firmware places beside the home key (page_header.h: `left += shift; width -= shift`); the mockup from
            # the bar's own left edge.
            self.assertEqual((mine['first'], mine['room'], mine['xs']), (first, room, [x + mine['shift'] for x in xs]), mine)


class TileSizes(unittest.TestCase):
    """A tile's size: sizes.ts, page_protocol.h and core/grid.py."""

    @classmethod
    def setUpClass(cls):
        compiler(), node()
        cls.names = ['single', 'wide', 'tall', 'square', 'full', '', 'huge', '3x2', '2x3', '1x9', '9x1', '0x1', '1x0', '10x2',
                     '3x22', '3X2', '3*2', ' 3x2', '3x2 ', 'x', '3x', 'x2', 'ax2'] + [f'{c}x{r}' for c in range(1, 10) for r in range(1, 10)]
        cls.grids = sorted({(s['columns'], s['rows']) for _, _, s in SHAPES} | {(c, r) for c in range(1, 9) for r in range(1, 9)})
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts('''
const grids = DATA.grids.map(([columns, rows]: number[]) => ({ columns, rows }));
console.log(JSON.stringify({
  spans: DATA.names.map((name: string) => spanOf(name)),
  rows: DATA.names.map((name: string) => sizeRows(name)), columns: DATA.names.map((name: string) => sizeColumns(name)),
  offered: grids.map((g: any) => DATA.rect.map(([c, r]: number[]) => spanOffered(c, r, g))),
  sizes: grids.map((g: any) => DATA.rect.map(([c, r]: number[]) => sizeFor(c, r, g))),
  hello: grids.map((g: any) => sizesOn(g)),
}));''', {'names': cls.names, 'grids': cls.grids, 'rect': [[c, r] for c in range(1, 10) for r in range(1, 10)]}, tmp)
            names = cpp_strings(cls.names)
            grids = ', '.join(f'{{{c}, {r}}}' for c, r in cls.grids)
            cls.cpp = build_and_run(f'''#include "components/smart_display/page_protocol.h"
#include <cstdio>
static const char *NAMES[] = {{{names}}};
static const unsigned GRIDS[][2] = {{{grids}}};
int main() {{
  for (const char *name : NAMES) {{
    unsigned c = 0, r = 0;
    const bool span = page_protocol::span_of(name, c, r);
    std::printf("span %d %u %u\\n", span ? 1 : 0, span ? c : 0, span ? r : 0);
  }}
  for (const auto &g : GRIDS) {{
    std::printf("offered");
    for (unsigned c = 1; c <= 9; ++c) for (unsigned r = 1; r <= 9; ++r) std::printf(" %d", page_protocol::span_offered(c, r, g[0], g[1]) ? 1 : 0);
    std::printf("\\naccepts");
    for (const char *name : NAMES) std::printf(" %d", page_protocol::accepts_size(name, g[0], g[1]) ? 1 : 0);
    // What the hello says it takes (tile_sizes, packages/core.yaml): the names that fit, then the spans.
    std::printf("\\nhello");
    for (const auto &size : page_protocol::TILE_SIZES) if (size.fits(g[0], g[1])) std::printf(" %s", size.name);
    for (unsigned c = 1; c <= g[0]; ++c) for (unsigned r = 1; r <= g[1]; ++r)
      if (page_protocol::span_offered(c, r, g[0], g[1])) std::printf(" %ux%u", c, r);
    std::printf("\\n");
  }}
}}
''', tmp)
        cls.firmware = {tag: [line.split()[1:] for line in cls.cpp.splitlines() if line.startswith(tag + ' ')] for tag in ('span', 'offered', 'accepts', 'hello')}

    def test_a_span_is_read_alike(self):
        for name, mine, (found, c, r) in zip(self.names, self.ts['spans'], self.firmware['span']):
            firmware = (int(c), int(r)) if found == '1' else None
            self.assertEqual(firmware, core.span_of(name), f'{name!r}: page_protocol::span_of and core.span_of')
            self.assertEqual(None if mine is None else (mine['columns'], mine['rows']), firmware, f'{name!r}: spanOf')

    def test_rows_and_columns_of_a_size(self):
        for name, rows, columns in zip(self.names, self.ts['rows'], self.ts['columns']):
            if name and name not in ('huge',) and core.is_size(name):
                self.assertEqual((rows, columns), (core.size_rows(name), core.size_columns(name)), name)

    def test_a_grid_offers_the_same_spans(self):
        rect = [(c, r) for c in range(1, 10) for r in range(1, 10)]
        for (gc, gr), mine, firmware in zip(self.grids, self.ts['offered'], self.firmware['offered']):
            python = [core.span_offered(c, r, core.Grid(gc, gr)) if gc * gr <= 64 else None for c, r in rect]
            self.assertEqual(mine, [v == '1' for v in firmware], f'{gc}x{gr}: spanOffered and page_protocol::span_offered')
            if gc * gr <= 64:
                self.assertEqual(mine, python, f'{gc}x{gr}: spanOffered and core.span_offered')

    def test_the_sizes_of_a_grid_are_those_its_hello_names(self):
        """A screen given another grid (firmware 0.53.0+) takes that grid's sizes, which its hello does not name yet: the
        add-on (core.sizes_on) and the editor (sizesOn) work them out as the hello would."""
        for (gc, gr), mine, firmware in zip(self.grids, self.ts['hello'], self.firmware['hello']):
            self.assertEqual(sorted(mine), sorted(firmware), f'{gc}x{gr}: sizesOn and the hello')
            if gc * gr <= 64:
                self.assertEqual(sorted(core.sizes_on(core.Grid(gc, gr))), sorted(firmware), f'{gc}x{gr}: core.sizes_on and the hello')

    def test_every_rectangle_the_editor_names_the_screen_takes(self):
        rect = [(c, r) for c in range(1, 10) for r in range(1, 10)]
        for (gc, gr), sizes, accepts in zip(self.grids, self.ts['sizes'], self.firmware['accepts']):
            accepted = {name for name, ok in zip(self.names, accepts) if ok == '1'}
            for (c, r), size in zip(rect, sizes):
                if size is None:
                    continue
                self.assertIn(size, accepted, f'{gc}x{gr}: sizeFor({c}, {r}) = {size}, which the screen refuses')
                if gc * gr <= 64:
                    self.assertEqual(core.Grid(gc, gr).dimensions(size), (c, r), f'{gc}x{gr}: {size} is not {c}x{r} in core')
            # And every span the screen takes is the size the editor gives its rectangle.
            for name in accepted:
                span = core.span_of(name)
                if span and span[0] <= 9 and span[1] <= 9:
                    self.assertEqual(sizes[rect.index(span)], name, f'{gc}x{gr}: {name}')


# Every type of the catalogue, and the types Home Assistant has that a screen can meet without a tile for them (in the
# top bar, or as a tile saved before its type went): the firmware and the editor answer alike for those too. Read from
# the catalogue, so a new type is compared without a line here.
DOMAINS = sorted(set(core.DOMAINS) | {'device_tracker', 'event', 'update', 'water_heater', 'valve', 'lawn_mower', 'siren'})
STATES = ['', 'on', 'off', 'unknown', 'unavailable', 'open', 'closed', 'opening', 'closing', 'home', 'not_home', 'Office',
          'playing', 'standby', 'paused', 'idle', 'docked', 'cleaning', 'error', 'returning', 'active', 'streaming',
          'recording', 'disarmed', 'armed_away', 'triggered', 'arming', 'pending', 'disarming', 'locked', 'unlocked',
          'locking', 'unlocking', 'jammed', 'heat', 'cool', 'heat_cool', 'auto', 'dry', 'fan_only', 'sunny', 'clear-night',
          'partlycloudy', 'cloudy', 'fog', 'rainy', 'pouring', 'snowy', 'snowy-rainy', 'hail', 'lightning',
          'lightning-rainy', 'windy', 'windy-variant', 'exceptional', 'above_horizon', 'below_horizon',
          '2026-09-30T10:00:00+00:00', '21.5', '85', '70', '69.9', '30', '29', '0', '-3', 'abc', '12abc']
CLASSES = ['', 'battery', 'smoke', 'door', 'temperature', 'moisture', 'tamper', 'carbon_monoxide']
UNITS = ['', '°C', '°F', 'lx', 'kWh', 'Wh', '%', 'W']
HUES = [None, (0, 100), (30, 50), (200, 9.6), (200, 9.4), (359.6, 80), (120, 5), (45.5, 72.3), (275, 40), (300, 100),
        (60, 25), (17, 63), (240, 100), (181, 33.3)] + [(h, s) for h in range(0, 361, 15) for s in (10, 45, 77, 100)]


def palette_cases():
    cases = []
    for domain in DOMAINS:
        for state in STATES:
            if domain in ('sensor', 'binary_sensor'):
                cases += [{'entity': f'{domain}.x', 'state': state, 'a': {'device_class': dc, 'unit_of_measurement': unit}}
                          for dc in CLASSES for unit in UNITS]
            elif domain == 'light':
                cases += [{'entity': 'light.x', 'state': state, 'a': {} if hs is None else {'hs_color': list(hs)}} for hs in HUES]
            elif domain == 'automation':
                cases += [{'entity': 'automation.x', 'state': state, 'a': {'current': current}, 'runs': runs}
                          for current in (0, 1) for runs in (False, True)]
            else:
                cases.append({'entity': 'screen.clock' if domain == 'screen' else f'{domain}.x', 'state': state, 'a': {}})
    return cases


class Colours(unittest.TestCase):
    """A card's colour: tile-palette.ts tileActive and accent against Tile::active and tile_controls::accent, with a
    lamp's own colour through tile_controls::lamp_color while it is on (runtime_tiles: the tile's palette). And the top
    bar's: header_bar.accent, the colour of an entity there, is tile_controls::accent wherever the bar shows one."""

    @classmethod
    def setUpClass(cls):
        compiler(), node()
        cls.cases = palette_cases()
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts('''
console.log(JSON.stringify(DATA.cases.map((c: any) => {
  const value = { state: c.state, a: c.a };
  return [tileActive(c.entity, value, Boolean(c.runs)), accent(c.entity, value)];
})));''', {'cases': cls.cases}, tmp)
            rows = []
            for c in cls.cases:
                a = c['a']
                hs = a.get('hs_color')
                # page_receiver.cpp: std::lround of the value clamped to its range.
                hue = math.floor(min(max(hs[0], 0), 360) + 0.5) if hs else 0
                saturation = math.floor(min(max(hs[1], 0), 100) + 0.5) if hs else 0
                rows.append(f'  {{{json.dumps(c["entity"])}, {json.dumps(c["state"])}, {json.dumps(a.get("device_class", ""))}, '
                            f'{json.dumps(a.get("unit_of_measurement", ""))}, {int(bool(c.get("runs")))}, {int(a.get("current", 0) > 0)}, '
                            f'{int(bool(hs))}, {hue}, {saturation}}}')
            cls.cpp = build_and_run('''#include "screen_text_en.h"
#define THEME_TEST
#include "components/smart_display/tile_controls.h"
#include <cstdio>
struct Case { const char *entity, *state, *device_class, *unit; int runs, running, hs, hue, saturation; };
static const Case CASES[] = {
''' + ',\n'.join(rows) + '''
};
int main() {
  for (const auto &c : CASES) {
    runtime_tiles::Tile t;
    t.entity = c.entity; t.state = c.state; t.received = true; t.device_class = c.device_class; t.unit = c.unit;
    if (c.runs) t.tap = "run";
    t.running = c.running; t.has_hs_color = c.hs; t.hue = c.hue; t.saturation = c.saturation;
    const bool on = t.active();
    const uint32_t plain = tile_controls::accent(t);
    uint32_t colour = plain;
    if (t.domain() == runtime_tiles::Domain::LIGHT && on && t.has_hs_color) colour = tile_controls::lamp_color(t.hue, t.saturation);
    std::printf("%d %u %u\\n", on ? 1 : 0, colour, plain);
  }
}
''', tmp)

    def test_active_and_accent_per_domain_and_state(self):
        firmware = [line.split() for line in self.cpp.splitlines()]
        self.assertEqual(len(firmware), len(self.cases))
        wrong = [(c, mine, (bool(int(on)), int(colour))) for c, mine, (on, colour, _) in zip(self.cases, self.ts, firmware)
                 if (mine[0], mine[1]) != (bool(int(on)), int(colour))]
        self.assertEqual(wrong[:10], [], f'{len(wrong)} of {len(self.cases)} cases differ')

    def test_the_top_bar_colours_an_entity_as_its_tile(self):
        # The bar keeps its calm grey for what is off (None) and a light's amber, not its lamp's colour. A type the
        # screen has no tile for (a device tracker, at home green as in Home Assistant) is the bar's alone.
        wrong, coloured = [], 0
        for c, line in zip(self.cases, self.cpp.splitlines()):
            if c['entity'].split('.')[0] not in core.DOMAINS:
                continue
            bar = header_bar.accent(c['entity'], {'state': c['state'], 'attributes': c['a']})
            if bar is None:
                continue
            coloured += 1
            if int(bar, 16) != int(line.split()[2]):
                wrong.append((c['entity'], c['state'], c['a'], bar, f'{int(line.split()[2]):06X}'))
        self.assertEqual(wrong[:10], [], f'{len(wrong)} of {coloured} coloured cases differ')
        self.assertGreater(coloured, 100)


class Taps(unittest.TestCase):
    """What a tap does, as the inspector says it (layout.ts ACTS_ON_TAP and SWITCHES_ON_TAP, tile-options.ts tapHint),
    against tile_controls::tap_route for every type of the catalogue: the types whose Automatic tap does something other
    than open a card, and those among them that switch, which stop switching when the tile is set to open its card. An
    automation has its own words in the editor (tapChoices, tapHint: a tap switches it, holding runs it) and is held to
    the firmware's apart. What happens before tap_route (a camera's full screen, a person's map, a calendar's or a
    to-do list's own tap: tile_tap_lvgl.h) is no part of these lists."""

    ROUTES = ('NONE', 'ACTION', 'CARD', 'OVERLAY', 'CUSTOM', 'LOCK')

    @classmethod
    def setUpClass(cls):
        compiler(), node()
        cls.domains = [d for d in core.DOMAINS if d != 'screen']
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts('console.log(JSON.stringify({ acts: ACTS_ON_TAP, switches: SWITCHES_ON_TAP }));', {}, tmp)
            cls.cpp = build_and_run('''#include "screen_text_en.h"
#define THEME_TEST
#include "components/smart_display/tile_controls.h"
#include <cstdio>
static const char *DOMAINS[] = {''' + cpp_strings(cls.domains) + '''};
int main() {
  for (const char *d : DOMAINS) {
    for (const char *tap : {"auto", "detail"}) for (int hold = 0; hold < 2; ++hold) {
      runtime_tiles::Tile t; t.entity = std::string(d) + ".x"; t.state = "off"; t.received = true; t.tap = tap;
      if (t.domain() == runtime_tiles::Domain::VACUUM) t.supported = 0xffffffff;  // a robot that can do nothing opens its card
      const auto route = tile_controls::tap_route(t, hold);
      std::printf("%s %s %d %d %s\\n", d, tap, hold, static_cast<int>(route.route), route.service.empty() ? "-" : route.service.c_str());
    }
  }
}
''', tmp)
        cls.routes = {}
        for line in cls.cpp.splitlines():
            domain, tap, hold, route, service = line.split()
            cls.routes[(domain, tap, hold == '1')] = (cls.ROUTES[int(route)], service)

    def acts(self, domain):
        """Whether a short Automatic tap does something of its own, not a card."""
        return self.routes[(domain, 'auto', False)][0] in ('ACTION', 'LOCK', 'CUSTOM')

    def test_the_types_whose_tap_acts_are_tap_routes(self):
        firmware = {d for d in self.domains if self.acts(d)}
        self.assertIn('automation', firmware)
        self.assertEqual(sorted(set(self.ts['acts'])), sorted(firmware - {'automation'}))

    def test_the_types_whose_tap_switches_are_tap_routes(self):
        firmware = {d for d in self.domains if self.acts(d) and self.routes[(d, 'auto', False)][1] == f'{d}.toggle'}
        self.assertEqual(sorted(set(self.ts['switches'])), sorted(firmware - {'automation'}))
        # Set to open its card, a tile that switched opens it instead, and so does holding it.
        for domain in self.ts['switches']:
            self.assertIn(self.routes[(domain, 'detail', False)][0], ('CARD', 'OVERLAY'), domain)
            self.assertIn(self.routes[(domain, 'auto', True)][0], ('CARD', 'OVERLAY'), domain)

    def test_an_automation_switches_on_a_tap_and_runs_when_held(self):
        self.assertEqual(self.routes[('automation', 'auto', False)], ('ACTION', 'automation.toggle'))
        self.assertEqual(self.routes[('automation', 'auto', True)], ('ACTION', 'automation.trigger'))


class LightPresets(unittest.TestCase):
    """A light's presets (module_light_presets.h, docs/LIGHT_PRESETS.md) in model/light-presets.ts: the colour of a disc
    (Home Assistant's temperature2rgb and hs2rgb) and its luminance, whether a disc writes its brightness, which preset a
    light shows."""

    HUES = [(h, s) for h in range(0, 361, 7) for s in range(0, 101, 5)]
    # (level, kind: 0 a brightness alone, 1 white, 2 colour, kelvin, hue, saturation)
    PRESETS = [(80, 1, 2700, 0, 0), (60, 2, 0, 280, 41), (30, 0, 0, 0, 0), (50, 2, 0, 2, 97), (100, 1, 6500, 0, 0)]
    # (on, white, level, kelvin, hue, saturation)
    LIGHTS = [(on, white, level, kelvin, hue, sat) for on in (0, 1) for white in (0, 1) for level in (29, 30, 31, 32, 59, 61, 79, 82, 100)
              for kelvin in (2650, 2700, 2751, 6450) for hue in (0, 279, 283, 284, 358) for sat in (38, 41, 44, 100)]

    TS = '''
const preset = (p: number[]) => p[1] === 1 ? { b: p[0], k: p[2] } : p[1] === 2 ? { b: p[0], h: p[3], s: p[4] } : { b: p[0] };
const lum = (c: number) => Math.round(luminosity(c) * 1e6);
const kelvins: string[] = [];
for (let k = 1000; k <= 15000; k += 50) kelvins.push(`${kelvinRgb(k)} ${lum(kelvinRgb(k))}`);
console.log(JSON.stringify({
  kelvin: kelvins,
  hue: DATA.hues.map((x: number[]) => `${hsRgb(x[0], x[1])} ${lum(hsRgb(x[0], x[1]))}`),
  level: DATA.presets.map((p: number[]) => `${Number(levelShown(preset(p), false))} ${Number(levelShown(preset(p), true))}`),
  shows: DATA.lights.map((l: number[]) => DATA.presets.map((p: number[]) =>
    shows(preset(p), { on: !!l[0], white: !!l[1], level: l[2], kelvin: l[3], hue: l[4], saturation: l[5] }) ? 1 : 0).join("")),
}));'''

    CPP = r'''#define LIGHT_PRESETS_TEST
#include "components/smart_display/module_light_presets.h"
#include <cmath>
#include <cstdio>
using namespace light_presets;
static const int HUES[][2] = {
@HUES@
};
static const int PRESETS[][5] = {
@PRESETS@
};
static const int LIGHTS[][6] = {
@LIGHTS@
};
static Preset preset(const int *p) { return make(p[0], p[2], p[3], p[4], p[1] == 1, p[1] == 2); }
static long lum(uint32_t c) { return std::lround(luminosity(c) * 1e6); }
int main() {
  for (int k = 1000; k <= 15000; k += 50) std::printf("kelvin %u %ld\n", kelvin_rgb(k), lum(kelvin_rgb(k)));
  for (const auto &h : HUES) std::printf("hue %u %ld\n", hs_rgb(h[0], h[1]), lum(hs_rgb(h[0], h[1])));
  for (const auto &p : PRESETS) {
    Presets off, on; on.levels = true; const auto x = preset(p);
    std::printf("level %d %d\n", off.label(x).empty() ? 0 : 1, on.label(x).empty() ? 0 : 1);
  }
  for (const auto &l : LIGHTS) {
    Light light; light.on = l[0]; light.white = l[1]; light.level = l[2]; light.kelvin = l[3]; light.hue = l[4]; light.saturation = l[5];
    std::printf("shows ");
    for (const auto &p : PRESETS) std::printf("%d", shows(preset(p), light) ? 1 : 0);
    std::printf("\n");
  }
}
'''

    @classmethod
    def setUpClass(cls):
        compiler(), node()
        table = lambda rows: ',\n'.join('{' + ','.join(map(str, r)) + '}' for r in rows)
        with tempfile.TemporaryDirectory() as tmp:
            cls.ts = run_ts(cls.TS, {'hues': cls.HUES, 'presets': cls.PRESETS, 'lights': cls.LIGHTS}, tmp)
            source = (cls.CPP.replace('@HUES@', table(cls.HUES)).replace('@PRESETS@', table(cls.PRESETS))
                      .replace('@LIGHTS@', table(cls.LIGHTS)))
            cls.cpp = build_and_run(source, tmp)

    def firmware(self, tag):
        return [line[len(tag) + 1:] for line in self.cpp.splitlines() if line.startswith(tag + ' ')]

    def same(self, tag, cases=None):
        fw, ts = self.firmware(tag), self.ts[tag]
        self.assertEqual(len(fw), len(ts), tag)
        wrong = [(case, t, f) for case, t, f in zip(cases or fw, ts, fw) if t != f]
        self.assertEqual(wrong[:3], [], f'{tag}: the editor is not module_light_presets.h in {len(wrong)} of {len(fw)} cases')
        return fw

    def test_the_colours_and_their_luminance_are_home_assistants(self):
        # A host compiler may fuse a multiply and an add (an FMA) that the glass and the browser round apart, so a channel
        # that lands on a half rounds one way or the other: a step of one is the same colour.
        for tag, cases in (('kelvin', None), ('hue', self.HUES)):
            fw, ts = self.firmware(tag), self.ts[tag]
            self.assertEqual(len(fw), len(ts), tag)
            def near(a, b):
                (ca, la), (cb, lb) = map(int, a.split()), map(int, b.split())
                return all(abs((ca >> s & 255) - (cb >> s & 255)) <= 1 for s in (0, 8, 16)) and abs(la - lb) <= 5000
            wrong = [(case, t, f) for case, t, f in zip(cases or fw, ts, fw) if not near(t, f)]
            self.assertEqual(wrong[:3], [], f'{tag}: the editor is not module_light_presets.h in {len(wrong)} of {len(fw)} cases')

    def test_a_disc_writes_its_brightness_as_the_module_does(self):
        self.same('level', self.PRESETS)

    def test_the_preset_a_light_shows_is_light_presets_shows(self):
        fw = self.same('shows', self.LIGHTS)
        self.assertTrue(any('1' in line for line in fw))


if __name__ == '__main__':
    unittest.main()
