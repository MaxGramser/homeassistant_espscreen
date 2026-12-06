# Rebuilds the faces the Han letters draw with (docs/TRANSLATING.md, "Letters").
# Noto Sans TC is the upstream (SIL OFL, its OFL.txt committed beside the faces as NotoSansTC-OFL.txt); this pins its
# exact build by SHA-256, instantiates it static at the three weights the text fonts use, and subsets each to exactly
# the letters the Han list holds plus printable ASCII (map-card labels mix scripts, and the add-on draws them from the
# same faces). Run after changing SCRIPT_GLYPHS_HAN in packages/core.yaml.
import hashlib
import importlib.util
import subprocess
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
UPSTREAM = ('https://raw.githubusercontent.com/google/fonts/main/ofl/notosanstc/'
            'NotoSansTC%5Bwght%5D.ttf')
SHA256 = '864727d210d54f2537bbe23b3a839436c3992af72de9322af5270897246bd44f'
WEIGHTS = (400, 500, 700)  # the fonts' weights: 400 and 500 the same list as the ten Roboto faces, 700 the tile names
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

spec = importlib.util.spec_from_file_location('i18n_tool', ROOT / 'tools' / 'i18n.py')
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

letters = tool.script_letters('han')
assert letters and all(ord(c) >= 0x2E80 for c in letters), 'core.yaml carries no Han list'
codepoints = sorted({ord(c) for c in letters} | set(range(0x20, 0x7F)))

cache = ROOT / 'tools' / '.cache' / 'NotoSansTC-wght.src.ttf'
if not cache.exists():
    data = urllib.request.urlopen(urllib.request.Request(UPSTREAM, headers={'User-Agent': 'curl/8'})).read()
    assert hashlib.sha256(data).hexdigest() == SHA256, 'the pinned Noto Sans TC build changed'
    cache.parent.mkdir(exist_ok=True)
    cache.write_bytes(data)
assert hashlib.sha256(cache.read_bytes()).hexdigest() == SHA256, 'the pinned Noto Sans TC build changed'

for weight in WEIGHTS:
    font = instancer.instantiateVariableFont(TTFont(str(cache), fontNumber=0), {'wght': weight}, inplace=False)
    options = subset.Options()
    options.glyph_names = False
    options.notdef_outline = True
    options.recalc_bounds = True
    options.layout_features = ['*']
    options.hinting = False
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=codepoints)
    subsetter.subset(font)
    # ESPHome positions extra glyphs using their face's ascender in Roboto's line box.
    with TTFont(ROOT / 'fonts' / f'Roboto-{weight}.ttf') as base:
        font['hhea'].ascent = round(base['hhea'].ascent * font['head'].unitsPerEm / base['head'].unitsPerEm)
    out = ROOT / 'fonts' / f'NotoSansTC-han-{weight}.ttf'
    font.save(str(out))
    (ROOT / 'screen_manager/app/fonts' / out.name).write_bytes(out.read_bytes())
    cmap = font.getBestCmap()
    missing = [c for c in letters if ord(c) not in cmap]
    print(f'{out.name}: {out.stat().st_size} bytes, {len(cmap)} glyphs, letters missing: {"".join(missing) or "none"}')
