"""Design study of a new clock card (12-10): tools/render/clock_study.h drawn by real LVGL on every board shape.

Host only: no firmware, storage or device changes. Five faces on every span a board's grid takes, with the board's own
fonts and digit steps (the fixed set: clock, setpoint, large setpoint, display, bedside), and their options on a 2x2.
Run with ESPHome's Python:
  ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" .venv-portal/bin/python tools/render/clock_study.py [build|sheets]
"""
import json, os, subprocess, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import profiles
WORK = ROOT / '.esphome/clock-study'
OUT = Path(os.environ.get('CLOCK_RENDER_OUT', str(WORK / 'out'))).resolve()
BOARDS = (('cyd', 'landscape', ['1x1', '2x1', '1x2', '2x2', 'full']),
          ('guition', 'landscape', ['1x1', '2x1', '1x2', '2x2', 'full']),
          ('waveshare7', 'landscape', ['1x1', '2x1', '1x2', '2x2', '3x2', 'full']),
          ('jc8012p4a1', 'landscape', ['1x1', '2x1', '1x2', '2x2', '3x2', 'full']),
          ('waveshare43', 'portrait', ['1x1', '1x2', 'full']))
DARK = ('guition', 'jc8012p4a1')
FACES = {1: 'Rand', 2: 'Stapel', 3: 'Hoek', 4: 'Ring', 5: 'Wijzerplaat', 6: 'Californië', 7: 'Waaier', 8: 'Zon', 9: 'Punten', 10: 'Woorden', 11: 'Band', 12: 'Getij', 13: 'Reus', 14: 'Banen', 15: 'Tank', 16: 'Cockpit', 17: 'LCD', 18: 'Station', 19: 'Duiker', 20: 'Ballen', 21: 'Zwervend uur', 22: 'Nixie', 23: 'Eén stip', 24: 'Pride banden', 25: 'Pride'}
# option variants (tag, C++ Opt initialiser, label)
OPTIONS = [('base', 'Opt{}', 'standaard'), ('n12', 'Opt{true,true,false,false,12}', '12 cijfers'),
           ('n0', 'Opt{true,true,false,false,0}', 'zonder cijfers'), ('nosec', 'Opt{false,true,false,false,4}', 'zonder seconden'),
           ('nodate', 'Opt{true,false,false,false,4}', 'zonder datum'), ('accent', 'Opt{true,true,true,false,4}', 'minuten in accent'),
           ('h12', 'Opt{true,true,false,true,4,23,47,12}', '12 uur, 11:47 PM')]
NAMES = {'cyd': 'CYD 2.8″ 320×240', 'guition': 'Guition 4″ 480×480', 'waveshare7': 'Waveshare 7″ 800×480',
         'jc8012p4a1': 'Guition P4 10.1″ 1280×800', 'waveshare43_portrait': 'Waveshare 4.3″ staand 480×800'}
TEXT = (('label', 'LABEL', 'Roboto-700.ttf'), ('note', 'SUBLABEL', 'Roboto-400.ttf'), ('note_big', 'SUBLABEL_BIG', 'Roboto-400.ttf'),
        ('headline', 'HEADLINE', 'Roboto-500.ttf'), ('value', 'WATCH_VALUE', 'Roboto-500.ttf'))
DIGITS = (('d_bedside', 'BEDSIDE', 'Roboto-400.ttf'), ('d_display', 'DISPLAY', 'Roboto-400.ttf'),
          ('d_large', 'LARGE_SETPOINT', 'Roboto-400.ttf'), ('d_setpoint', 'SETPOINT', 'Roboto-400.ttf'),
          ('d_clock', 'CLOCK_DIGITS', 'Roboto-500.ttf'), ('d_value', 'WATCH_VALUE', 'Roboto-500.ttf'))

def tile_steps(b, o, s, side):
    """The study's new digit steps: what the board's own cards need for the time, as large as each fits (Roboto: "00" is
    1.124 of the size wide, "10:08" 2.49, a digit 0.731 tall; hours over minutes with a seventh of a digit between)."""
    W, Hh, cols, rows = side['width'], side['height'], side['columns'], side['rows']
    m, gx, gy, top, foot, pad = (int(s[k]) for k in ('GRID_MARGIN', 'GRID_GAP_X', 'GRID_GAP_Y', 'SCROLL_Y', 'PAGE_BAR_H', 'TILE_PAD'))
    cw = (W - 2 * m - (cols - 1) * gx) / cols; ch = (Hh - top - foot - (rows - 1) * gy) / rows
    def inner(c, r): return c * cw + (c - 1) * gx - 2 * pad - 2, r * ch + (r - 1) * gy - 2 * pad - 2
    def best(c, r):
        if c > cols or r > rows: return 0
        iw, ih = inner(c, r)
        line = min(iw / 2.49, ih / 0.731); stack = min(iw / 1.124, ih / (0.731 * (2 + 1 / 7)))
        return int(max(line, stack) * 0.97)
    existing = sorted(int(float(s.get(f'FONT_{k}_SIZE', 0) or 0)) for _, k, _ in DIGITS)
    out = []
    for role, span in (('d_tile_m', (1, 2)), ('d_tile_w', (2, 1)), ('d_tile_s', (1, 1))):
        z = best(*span)
        if z < 16 or any(abs(z - e) <= e * 0.15 for e in existing + [x for _, x in out]): continue
        out.append((role, z))
    if int(s.get('BEDSIDE_OWN_DIGITS', 1)) == 0: out = []  # a 4 MB board keeps its fonts
    print(name(b, o), 'new steps', out)
    return out

def name(b, o): return b if o == 'landscape' else b + '_portrait'

def project():
    shapes = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
    chars = ''.join(dict.fromkeys(''.join(chr(i) for i in range(32, 127)) + '°·'))
    fonts, boards, done = [], [], set()
    for b, o, _ in BOARDS:
        s = profiles.substitutions(f'checkout/{b}.yaml'); side = shapes[f'checkout/{b}.yaml']['orientations'][o]
        steps = []
        for role, size in tile_steps(b, o, s, side): steps.append((role, size, 'Roboto-400.ttf'))
        for role, key, file in DIGITS:
            size = int(float(s.get(f'FONT_{key}_SIZE', 0) or 0))
            if size < 16: continue
            steps.append((role, size, file))
        key = name(b, o)
        if key not in done:
            done.add(key)
            for role, k2, file in TEXT:
                fonts.append(f'  - file: "{ROOT}/fonts/{file}"\n    id: {name(b, o)}_{role}\n    size: {s["FONT_" + k2 + "_SIZE"]}\n    bpp: 4\n'
                             f'    glyphs: {json.dumps(chars, ensure_ascii=False)}\n')
            for role, size, file in steps:
                fonts.append(f'  - file: "{ROOT}/fonts/{file}"\n    id: {key}_{role}\n    size: {size}\n    bpp: 4\n'
                             f'    glyphs: ":0123456789"\n')
        nums = [side['width'], side['height'], round(float(s['DISPLAY_DPI'])), side['columns'], side['rows'],
                *[int(s[k]) for k in ('SCROLL_Y', 'PAGE_BAR_H', 'GRID_MARGIN', 'GRID_GAP_X', 'GRID_GAP_Y', 'TILE_RADIUS', 'TILE_PAD')]]
        steps.sort(key=lambda x: -x[1])
        seen = []; uniq = [r for r, z, _ in steps if not (z in seen or seen.append(z))]
        fs = ', '.join(f'id({key}_{role})->get_lv_font()' for role, _, _ in TEXT)
        ds = ', '.join(f'id({key}_{r})->get_lv_font()' for r in uniq)
        boards.append('{"' + name(b, o) + '", "' + s['LOOK'] + '", ' + ', '.join(map(str, nums)) + ', {' + fs + ', nullptr, {' + ds + '}}}')
        print(name(b, o), 'digit steps', [(r, z) for r, z, _ in steps])
    (WORK / 'study.h').write_text((ROOT / 'tools/render/clock_study.h').read_text().replace('"../../components/', f'"{ROOT}/components/'))
    lam = 'using namespace clock_study;\n'
    lam += 'std::vector<Board> boards = {' + ', '.join(boards) + '};\n'
    lam += 'for (auto &b : boards) {\n'
    for b, o, sizes in BOARDS:
        cond = f'std::string(b.name)=="{name(b, o)}"'
        for z in sizes:
            for face in FACES:
                lam += f'  if ({cond}) render(b,"{OUT}","{z}",{face},Opt{{}},"base",false);\n'
                if b in DARK: lam += f'  if ({cond}) render(b,"{OUT}","{z}",{face},Opt{{}},"base",true);\n'
        if b in ('guition', 'jc8012p4a1', 'cyd'):
            for tag, init, _ in OPTIONS[1:]:
                for face in FACES:
                    lam += f'  if ({cond}) render(b,"{OUT}","2x2",{face},{init},"{tag}",false);\n'
    lam += '}\nprintf("CUTS %d\\n", cuts);\nexit(0);'
    return f'''esphome:
  name: clock-study
  includes: ["{WORK}/study.h"]
  platformio_options:
    build_flags: [-DLV_USE_SNAPSHOT=1]
  on_boot:
    priority: -100
    then:
      - lambda: |-
{chr(10).join('          ' + line for line in lam.splitlines())}
host:
logger:
  level: WARN
display:
  - platform: sdl
    id: glass
    dimensions:
      width: 1280
      height: 1280
    auto_clear_enabled: false
    update_interval: never
font:
{''.join(fonts)}
lvgl:
  default_font: guition_note
  displays: glass
  pages:
    - id: study
      pad_all: 0
      scrollable: false
      widgets:
        - label:
            hidden: true
            text: ""
        - line:
            hidden: true
            points: ["0, 0", "1, 1"]
'''

def build():
    WORK.mkdir(parents=True, exist_ok=True); OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.glob('*'): old.unlink()
    config = WORK / 'clock-study.yaml'; config.write_text(project())
    esphome = os.environ.get('ESPHOME', str(Path(sys.executable).with_name('esphome'))).split()
    result = subprocess.run([*esphome, 'compile', str(config)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (WORK / 'build.log').write_text(result.stdout)
    if result.returncode: print(result.stdout[-7000:]); raise SystemExit(result.returncode)
    program = WORK / '.esphome/build/clock-study/.pioenvs/clock-study/program'
    env = {**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'SDL_RENDER_DRIVER': 'software'}
    result = subprocess.run([str(program)], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
    (WORK / 'render.log').write_text(result.stdout)
    print('\n'.join(l for l in result.stdout.splitlines() if l.startswith(('CUT', 'OVERFLOW')))[:4000])
    print([l for l in result.stdout.splitlines() if l.startswith('CUTS')])
    if result.returncode: print(result.stdout[-4000:]); raise SystemExit(result.returncode)

def sheets():
    for path in OUT.glob('*.ppm'):
        with Image.open(path) as im: im.save(path.with_suffix('.png'))
        path.unlink()
    font = ImageFont.truetype(str(ROOT / 'fonts/Roboto-500.ttf'), 30); small = ImageFont.truetype(str(ROOT / 'fonts/Roboto-400.ttf'), 20)
    def sheet(fname, title, cells, dark=False, cols=None, crop=None):
        ims = []
        for label, f in cells:
            p = OUT / f'{f}.png'
            if not p.exists(): continue
            im = Image.open(p).convert('RGB')
            if crop: im = im.crop(crop(im))
            if im.width <= 330: im = im.resize((im.width * 2, im.height * 2), Image.Resampling.NEAREST)
            ims.append((label, im))
        if not ims: return
        cw = max(im.width for _, im in ims); chh = max(im.height for _, im in ims)
        cols = cols or max(1, min(len(ims), 2800 // (cw + 24))); rows = (len(ims) + cols - 1) // cols
        canvas = Image.new('RGB', (cols * (cw + 24) + 24, rows * (chh + 50) + 80), '#111' if dark else '#f5f6f8'); d = ImageDraw.Draw(canvas)
        d.text((24, 22), title, font=font, fill='#e8eaed' if dark else '#17202c')
        for i, (label, im) in enumerate(ims):
            x = 24 + (i % cols) * (cw + 24); y = 80 + (i // cols) * (chh + 50)
            d.text((x, y), label, font=small, fill='#9aa4ae' if dark else '#56616d'); canvas.paste(im, (x, y + 26))
        canvas.save(OUT / f'sheet-{fname}.png')
    for b, o, sizes in BOARDS:
        bn = name(b, o)
        for dark in (False, True):
            if dark and b not in DARK: continue
            sfx = '-dark' if dark else ''
            # one sheet per board: rows are faces, columns are sizes
            cells = [(f'{FACES[fa]} · {z}', f'{bn}-{z}-{fa}-base{sfx}') for fa in FACES for z in sizes]
            sheet(f'{bn}{sfx}', f'{NAMES[bn]} · vijf faces op elke maat' + (' · donker' if dark else ''), cells, dark, cols=len(sizes))
        if b in ('guition', 'jc8012p4a1', 'cyd'):
            cells = [(f'{FACES[fa]} · {lab}', f'{bn}-2x2-{fa}-{tag}') for fa in FACES for tag, _, lab in OPTIONS]
            sheet(f'{bn}-options', f'{NAMES[bn]} · opties op een kaart van 2×2', cells, False, cols=len(OPTIONS))

if __name__ == '__main__':
    step = sys.argv[1] if len(sys.argv) > 1 else 'all'
    if step in ('build', 'all'): build()
    if step in ('sheets', 'all'): sheets()
