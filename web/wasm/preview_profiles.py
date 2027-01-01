"""The profiles the preview is built with: one for every way a board's glass is drawn.

The firmware sizes itself to its glass while it is built (packages/looks/, docs/RESPONSIVE.md): the fonts, the pictures,
the frame of a page and what the boot hands the shared code all follow from the board's files. The preview holds that
result for every board there is, so what it draws is a screen's own picture to the pixel, whatever the glass's pixels
and density. Boards that resolve to the same picture share a profile (the 10.1-inch panels do), and a board that
differs in one number has its own: told by what is drawn, never by a list of boards or by the density alone.

Read by the generator (generate_host_ui.py), by the manifest's fingerprint (generate_renderer_manifest.py) and, as
web/src/wasm/renderer.json, by the editor and the tests that start a preview.
"""
from dataclasses import dataclass
import json
from pathlib import Path
import re
import sys

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import profiles  # noqa: E402
sys.path.insert(0, str(ROOT / 'components/smart_display'))
import screen_text_gen  # noqa: E402

# How far a board has been tried, most first (STATUSES in tools/generate_board_shapes.py, boards.yaml `status`).
TRIED = ('stable', 'new', 'experimental')
# A custom 720px/4-inch display can be designed before hardware support exists: the Guition's file at another density.
DESIGN = ('design_254', 254, 'standard', 'checkout/guition.yaml')
# The widgets of the home page the preview makes itself; the rest of the core's pages belong to a screen.
KEPT_WIDGETS = {'lbl_room', 'lbl_time', 'tile_scroll', 'page_prev', 'page_number', 'page_next'}


class _Loader(yaml.SafeLoader):
    pass


for _tag in ('!extend', '!lambda'):
    _Loader.add_constructor(_tag, lambda loader, node: loader.construct_scalar(node))


def section(text, key):
    return re.search(r'^' + key + r':\n.*?(?=^[a-z_]+:|\Z)', text, re.M | re.S)[0]


def density(dpi, raw):
    """The DISPLAY_DPI a profile is built with, from its board's raw substitutions: that board's own density, with the
    decimals its file states, when it is the density the profile stands for. Every size the look works out is then the
    one that board's firmware has: at 124.4 dpi an icon circle is 40 px, at a rounded 124 it is 39, a pixel off the
    screen. A profile made for a density no board has (DESIGN borrows the Guition's file) takes its own number."""
    own = str(raw.get('DISPLAY_DPI', '')).strip('"')
    try:
        return own if own and round(float(own)) == dpi else str(dpi)
    except ValueError:
        return str(dpi)


def every_script(raw):
    """The letters of every script a screen can be built with (packages/core.yaml, SCRIPT_GLYPHS_<SCRIPT>). A screen
    carries those of its own language alone; the preview draws the screens of every language with one set of fonts
    (GitHub #465). It shows no more than a screen does: the app leaves the letters a screen's language does not carry out
    of the names it sends, to a preview too, and has them as boxes in a title (screen_manager/app/drawn_text.py)."""
    # Roboto carries these scripts; Hebrew is selected separately in drawn() for its Noto Sans extra face.
    return ''.join(value for key, value in sorted(raw.items())
                   if key.startswith('SCRIPT_GLYPHS_') and key != 'SCRIPT_GLYPHS_HEBREW')


@dataclass(frozen=True)
class Drawn:
    """What a board's files resolve to, as far as the preview draws it."""
    values: dict       # every substitution, worked out
    fonts: tuple       # the `font:` section of each of its files, in ESPHome's order
    images: list       # the core's pictures
    lvgl: dict         # the theme, the styles, the default font and the home page with the widgets the preview makes
    cards: tuple       # the boot lines that make the cards
    boot: tuple        # the boot lines that bind fonts, paints, the settings hold and the finger

    def picture(self):
        """Everything above that reaches a pixel or a finger, as one text: two boards with the same are one profile."""
        return json.dumps([self.fonts, self.images, self.lvgl, self.cards, self.boot], sort_keys=True)


def drawn(entry, dpi):
    raw = profiles.raw_substitutions(ROOT / entry)
    raw['DISPLAY_DPI'] = density(dpi, raw)
    raw['SCRIPT_GLYPHS'] = every_script(raw)
    values = profiles.evaluate(raw)
    values.update(CAMERA_PAINT_FILL='', CALIBRATION_PAINT_FILL='')
    if 'he' in screen_text_gen.languages():
        values['HEBREW_GLYPHS'] = values['SCRIPT_GLYPHS_HEBREW']
    core = profiles.resolve(profiles.CORE.read_text(), values)
    texts = [profiles.resolve(path.read_text(), values) for path in profiles.files(entry)]
    lvgl = yaml.load(section(core, 'lvgl'), Loader=_Loader)['lvgl']
    home = next(page for page in lvgl['pages'] if page['id'] == 'home_page')
    # The cards are no YAML widgets: the firmware makes them at boot, one per cell of the runtime grid
    # (runtime_tiles::make_cells), and the host runs that same boot line.
    home['widgets'] = [widget for widget in home['widgets'] if next(iter(widget.values())).get('id') in KEPT_WIDGETS]
    for widget in home['widgets']:
        next(iter(widget.values())).pop('on_click', None)  # host connects the same firmware navigation guard
    cards = re.findall(r'runtime_tiles::card_look = \{[^;]+\};|runtime_tiles::make_cells\([^;]+\);', core)
    if len(cards) != 2:
        raise RuntimeError('packages/core.yaml changed how it makes the cards: check card_look and make_cells')
    return Drawn(values, tuple(section(text, 'font') for text in texts if re.search(r'^font:\n', text, re.M)),
                 yaml.load(section(core, 'image'), Loader=_Loader)['image'],
                 {key: lvgl[key] for key in ('default_font', 'theme', 'style_definitions')} | {'home': home},
                 tuple(cards), _boot(core, values))


def _boot(core, values):
    """The on_boot statements of the shared core the preview runs: read there rather than kept in a second list."""
    paints = re.search(r'theme::paints = \[\]\(\) \{.*?\n\s*\};', core, re.S)[0]
    # The fonts and pictures the core hands the shared code: the runtime's, every page's top bar (detail_bar), the page
    # bar's and the effects page's.
    bindings = re.findall(r'\w+::\w+ = id\(\w+\)->get_lv_(?:font|image_dsc)\(\);', core)
    # The icon font behind each text font (text_icons.h): an emoji in a title or a name comes as an icon's character.
    text_icons = re.search(r'text_icons::bind\([^;]+;', core)[0]
    # Settings use the same fonts and long-press strip as the physical screen. Its geometry and touch tolerances come
    # from the resolved boot code, so profile updates also reach the preview.
    hold = re.search(r'settings_screen::attach_hold\([^;]+;', core)[0].replace('id(home_page)->obj', 'lv_screen_active()')
    limits = re.findall(r'settings_screen::(?:hold_limit|tap_limit) = [^;]+;', core)
    touch = re.findall(r'screen_input::(?:touch_guard|edge_swipe)\.configure\([^;]+\);|screen_input::edge_snap_band = [^;]+;',
                       values.get('BOOT_TOUCH', ''))
    # The styles get their colours after the widgets wear them, which LVGL has to be told once (packages/core.yaml's boot
    # says why): without it the page keys stood in LVGL's own grey, dark on dark in the dark look.
    return (paints, 'theme::paints();', 'lv_obj_report_style_change(nullptr);', *bindings, text_icons, *touch, *limits, hold,
            f'runtime_tiles::grid_bind(tile_scroll, {values["GRID_MARGIN"]}, {values["PAGE_BAR_H"]});')


@dataclass(frozen=True)
class Profile:
    key: str        # names its generated folder, its C++ namespace and its font pack: the board it is made from
    dpi: int
    look: str
    tier: str       # which of the two previews draws it (toolchain.TIERS): its boards' own modules
    entry: str      # the board's entry its sizes are read from
    boards: tuple   # the boards drawn with it
    drawn: Drawn


def variants():
    """Every profile, the one that stands for its density first: a glass with no board of its own (a preview screen
    somebody sized by hand, a test) is drawn with the board of that density that was tried furthest, then the one that
    came first into the catalogue (its order in boards.yaml)."""
    shapes = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
    entries = sorted((entry for entry in shapes if entry.startswith('checkout/')),
                     key=lambda entry: (TRIED.index(shapes[entry]['catalog']['status']), shapes[entry]['catalog']['order'], entry))
    found = {}
    for entry in entries:
        shape = shapes[entry]
        look = drawn(entry, shape['dpi'])
        found.setdefault((shape['dpi'], shape['look'], shape['tier'], look.picture()), []).append((entry, shape['board'], look))
    made = [Profile(boards[0][1], dpi, look, tier, boards[0][0], tuple(sorted(board for _, board, _ in boards)), boards[0][2])
            for (dpi, look, tier, _), boards in found.items()]
    key, dpi, look, entry = DESIGN
    if not any((profile.dpi, profile.look) == (dpi, look) for profile in made):
        made.append(Profile(key, dpi, look, 'full', entry, (), drawn(entry, dpi)))
    return sorted(made, key=lambda profile: (profile.dpi, profile.look))
