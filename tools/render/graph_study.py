"""Design study (12-09): a graph's line and fill before and now, tools/render/graph_study.h drawn by real LVGL in RGB565.

Host only: no firmware, storage or device changes. Each board gets its own density and look.
Run with ESPHome's Python:  python tools/render/graph_study.py
"""
import json, os, subprocess, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import profiles
WORK = ROOT / '.esphome/graph-study'
OUT = Path(os.environ.get('GRAPH_RENDER_OUT', str(WORK / 'out'))).resolve()
BOARDS = ('cyd', 'guition', 'jc8012p4a1')
VARIANTS = {'A': 'A  until 12-09', 'B': 'B  exact (open card)', 'E': 'E  study', 'G': 'G  firmware, PSRAM', 'H': 'H  firmware, CYD'}


def project():
    shapes = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
    boards = []
    for b in BOARDS:
        s = profiles.substitutions(f'checkout/{b}.yaml'); side = shapes[f'checkout/{b}.yaml']['orientations']['landscape']
        boards.append('{"' + b + '", "' + s['LOOK'] + '", ' + f'{side["width"]}, {side["height"]}, {round(float(s["DISPLAY_DPI"]))}' + '}')
    (WORK / 'study.h').write_text((ROOT / 'tools/render/graph_study.h').read_text().replace('"../../components/', f'"{ROOT}/components/'))
    lam = 'std::vector<graph_study::Board> boards = {' + ', '.join(boards) + '};\n'
    lam += f'for (auto &b : boards) for (int dark=0;dark<2;++dark) graph_study::render(b,"{OUT}",dark);\nexit(0);'
    return f'''esphome:
  name: graph-study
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
lvgl:
  displays: glass
  pages:
    - id: study
      pad_all: 0
      scrollable: false
      widgets:
        - line:
            hidden: true
            points: ["0, 0", "1, 1"]
'''


def sheet():
    for path in OUT.glob('*.ppm'):
        with Image.open(path) as im: im.save(path.with_suffix('.png'))
        path.unlink()
    font = ImageFont.truetype(str(ROOT / 'fonts/Roboto-500.ttf'), 26)
    for b in BOARDS:
        for dark in ('', '-dark'):
            cells = [Image.open(OUT / f'{b}-{v}{dark}.png').convert('RGB') for v in VARIANTS]
            scale = 2 if cells[0].width < 400 else 1
            w, h = cells[0].width * scale, cells[0].height * scale
            canvas = Image.new('RGB', (len(cells) * (w + 24) + 24, h + 90), '#f5f6f8')
            d = ImageDraw.Draw(canvas)
            for j, (label, im) in enumerate(zip(VARIANTS.values(), cells)):
                d.text((24 + j * (w + 24), 24), f'{b}{" dark" if dark else ""}  {label}', font=font, fill='#17202c')
                canvas.paste(im.resize((w, h), Image.Resampling.NEAREST), (24 + j * (w + 24), 70))
            canvas.save(OUT / f'sheet-{b}{dark}.png')


def main():
    WORK.mkdir(parents=True, exist_ok=True); OUT.mkdir(parents=True, exist_ok=True)
    config = WORK / 'graph-study.yaml'; config.write_text(project())
    esphome = os.environ.get('ESPHOME', str(Path(sys.executable).with_name('esphome')))
    result = subprocess.run(esphome.split() + ['compile', str(config)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (WORK / 'build.log').write_text(result.stdout)
    if result.returncode: print(result.stdout[-7000:]); raise SystemExit(result.returncode)
    program = WORK / '.esphome/build/graph-study/.pioenvs/graph-study/program'
    env = {**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'SDL_RENDER_DRIVER': 'software'}
    result = subprocess.run([str(program)], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
    (WORK / 'render.log').write_text(result.stdout)
    if result.returncode: print(result.stdout[-4000:]); raise SystemExit(result.returncode)
    sheet(); print(OUT)


if __name__ == '__main__':
    main()
