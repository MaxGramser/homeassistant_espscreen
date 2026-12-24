"""Design study of the clock tile's own page (2026-12-18): tools/render/clock_detail_study.h drawn by real LVGL.

Host only: no firmware, storage or device changes. One page per board shape, with the board's own text fonts and only
the digit steps it already has; light on every board, dark on the boards that ship dark.
Run with ESPHome's Python:
  ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" .venv-portal/bin/python tools/render/clock_detail_study.py [build|sheets]
"""
import json, os, re, subprocess, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import profiles
WORK = ROOT / '.esphome/clock-detail-study'
OUT = Path(os.environ.get('CLOCK_DETAIL_OUT', str(WORK / 'out'))).resolve()
BOARDS = (('jc8012p4a1', 'landscape'), ('waveshare7', 'landscape'), ('guition', 'landscape'),
          ('waveshare43', 'portrait'), ('cyd', 'landscape'))
DARK = ('guition', 'jc8012p4a1')
NAMES = {'cyd': 'CYD 2.8″ 320×240', 'guition': 'Guition 4″ 480×480', 'waveshare7': 'Waveshare 7″ 800×480',
         'jc8012p4a1': 'Guition P4 10.1″ 1280×800', 'waveshare43_portrait': 'Waveshare 4.3″ staand 480×800'}
TEXT = (('label', 'LABEL', 'Roboto-700.ttf'), ('note', 'SUBLABEL', 'Roboto-400.ttf'), ('note_big', 'SUBLABEL_BIG', 'Roboto-400.ttf'),
        ('headline', 'HEADLINE', 'Roboto-500.ttf'), ('value', 'WATCH_VALUE', 'Roboto-500.ttf'))
# the digit steps a board already has (docs/RESPONSIVE.md); the page adds none
DIGITS = (('d_display', 'DISPLAY', 'Roboto-400.ttf'), ('d_tile', 'TILE', 'Roboto-400.ttf'),
          ('d_large', 'LARGE_SETPOINT', 'Roboto-400.ttf'), ('d_setpoint', 'SETPOINT', 'Roboto-400.ttf'),
          ('d_clock', 'CLOCK_DIGITS', 'Roboto-500.ttf'), ('d_value', 'WATCH_VALUE', 'Roboto-500.ttf'))

def name(b, o): return b if o == 'landscape' else b + '_portrait'

def project():
    shapes = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
    chars = ''.join(dict.fromkeys(''.join(chr(i) for i in range(32, 127)) + '°·'))
    fonts, boards = [], []
    for b, o in BOARDS:
        s = profiles.substitutions(f'checkout/{b}.yaml'); side = shapes[f'checkout/{b}.yaml']['orientations'][o]
        key = name(b, o)
        for role, k2, file in TEXT:
            fonts.append(f'  - file: "{ROOT}/fonts/{file}"\n    id: {key}_{role}\n    size: {s["FONT_" + k2 + "_SIZE"]}\n    bpp: 4\n'
                         f'    glyphs: {json.dumps(chars, ensure_ascii=False)}\n')
        steps, seen = [], set()
        for role, k2, file in DIGITS:
            size = int(float(s.get(f'FONT_{k2}_SIZE', 0) or 0))
            if size < 16 or size in seen: continue
            seen.add(size); steps.append((role, size, file))
            fonts.append(f'  - file: "{ROOT}/fonts/{file}"\n    id: {key}_{role}\n    size: {size}\n    bpp: 4\n    glyphs: ":0123456789"\n')
        steps.sort(key=lambda x: -x[1])
        fs = ', '.join(f'id({key}_{role})->get_lv_font()' for role, _, _ in TEXT)
        ds = ', '.join(f'id({key}_{r})->get_lv_font()' for r, _, _ in steps)
        radius = int(s['TILE_RADIUS'])
        boards.append(f'{{"{key}", "{s["LOOK"]}", {side["width"]}, {side["height"]}, {round(float(s["DISPLAY_DPI"]))}, {radius}, {{{fs}, {{{ds}}}}}}}')
        print(key, 'digit steps', [(r, z) for r, z, _ in steps])
    (WORK / 'study.h').write_text((ROOT / 'tools/render/clock_detail_study.h').read_text().replace('"../../components/', f'"{ROOT}/components/'))
    lam = 'using namespace clock_detail;\n'
    lam += 'std::vector<Board> boards = {' + ', '.join(boards) + '};\n'
    lam += 'for (auto &b : boards) {\n  render(b,"' + str(OUT) + '",false);\n'
    lam += '  std::string n=b.name; if (' + '||'.join(f'n=="{d}"' for d in DARK) + ') render(b,"' + str(OUT) + '",true);\n}\n'
    lam += 'printf("CUTS %d\\n", cuts);\nexit(0);'
    return f'''esphome:
  name: clock-detail-study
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
    config = WORK / 'clock-detail-study.yaml'; config.write_text(project())
    esphome = os.environ.get('ESPHOME', str(Path(sys.executable).with_name('esphome'))).split()
    result = subprocess.run([*esphome, 'compile', str(config)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (WORK / 'build.log').write_text(result.stdout)
    if result.returncode: print(result.stdout[-7000:]); raise SystemExit(result.returncode)
    program = WORK / '.esphome/build/clock-detail-study/.pioenvs/clock-detail-study/program'
    env = {**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'SDL_RENDER_DRIVER': 'software'}
    result = subprocess.run([str(program)], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
    (WORK / 'render.log').write_text(result.stdout)
    print('\n'.join(l for l in result.stdout.splitlines() if l.startswith(('CUT', 'PAGE'))))
    if result.returncode: print(result.stdout[-4000:]); raise SystemExit(result.returncode)

def sheets():
    for path in OUT.glob('*.ppm'):
        with Image.open(path) as im: im.save(path.with_suffix('.png'))
        path.unlink()
    font = ImageFont.truetype(str(ROOT / 'fonts/Roboto-500.ttf'), 30); small = ImageFont.truetype(str(ROOT / 'fonts/Roboto-400.ttf'), 20)
    rows = []
    for b, o in BOARDS:
        for dark in (False, True):
            if dark and b not in DARK: continue
            key = name(b, o) + ('-dark' if dark else '')
            pages = sorted(OUT.glob(f'{key}-p*.png'), key=lambda p: int(p.stem.rsplit('-p', 1)[1]))
            ims = []
            for p in pages:
                im = Image.open(p).convert('RGB')
                if im.width <= 330: im = im.resize((im.width * 2, im.height * 2), Image.Resampling.NEAREST)
                ims.append(im)
            if not ims: continue
            label = NAMES[name(b, o)] + (' · donker' if dark else '') + f' · {len(ims)} pagina' + ('s' if len(ims) > 1 else '')
            rows.append((label, key, ims))
            gap = 24; w = sum(i.width for i in ims) + gap * (len(ims) + 1); h = max(i.height for i in ims) + 110
            c = Image.new('RGB', (w, h), '#e9ebee'); d = ImageDraw.Draw(c); x = gap
            d.text((gap, 24), f'Klok · detailscherm · {label}', font=font, fill='#17202c')
            for im in ims: c.paste(im, (x, 86)); x += im.width + gap
            c.save(OUT / f'sheet-{key}.png')

if __name__ == '__main__':
    step = sys.argv[1] if len(sys.argv) > 1 else 'all'
    if step in ('build', 'all'): build()
    if step in ('sheets', 'all'): sheets()
