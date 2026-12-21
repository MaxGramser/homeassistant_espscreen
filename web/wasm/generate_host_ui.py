"""Generate the host's LVGL setup with ESPHome, using the firmware YAML.

Only the display/touch transport and action wiring are host-owned. Styles, widgets,
font bitmaps and font rasterization come from the same sources as the device.
Unknown ESPHome code-generation shapes fail the build instead of silently falling
back to a second renderer.
"""
import copy
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

import yaml
import esphome
from importlib.metadata import version

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'components/smart_display'))
import screen_text_gen
from preview_profiles import KEPT_WIDGETS, variants

OUT = ROOT / 'web/wasm/generated'
WORK = ROOT / '.esphome/wasm-codegen'
# Every profile's glyphs and pictures, one file each: the browser fetches its glass's (web/src/wasm/load.ts).
PACKS = ROOT / 'web/src/wasm/fonts'


class Extend(str):
    """The id of an `- id: !extend <id>` item: it adds to the item with that id instead of being one of its own."""


class FontLoader(yaml.SafeLoader):
    pass


FontLoader.add_constructor('!extend', lambda loader, node: Extend(loader.construct_scalar(node)))


def extended(items):
    """A list as ESPHome merges it: an `!extend` item merges into the item with its id (its lists add on), wherever
    in the packages either one stands. A feature adds glyphs to a shared icon font this way (audio-player.yaml)."""
    from esphome.components.packages import merge_config
    plain = [dict(item) for item in items if not isinstance(item.get('id'), Extend)]
    by_id = {item.get('id'): item for item in plain}
    for item in items:
        if isinstance(item.get('id'), Extend):
            if item['id'] not in by_id:
                raise RuntimeError(f'!extend {item["id"]}: no font with that id in the profile')
            target = by_id[item['id']]
            target.update(merge_config(target, {k: v for k, v in item.items() if k != 'id'}))
    return plain


def generate(profile):
    """One profile's UI and fonts into its own folder and font pack (preview_profiles.Profile)."""
    out, work = OUT / profile.key, WORK / profile.key
    out.mkdir(parents=True, exist_ok=True)
    work.mkdir(parents=True, exist_ok=True)
    board = profile.drawn
    # ESPHome takes some ten seconds a profile. One whose board, fonts, pictures, ESPHome and generator are those of the
    # last build on this machine, and whose files stand as it left them, is not asked again.
    made = [out / 'ui.h', out / 'fonts.h', PACKS / f'{profile.key}.bin', OUT / 'font.h', OUT / 'font.cpp']
    asked = hashlib.sha256(b'\0'.join([board.picture().encode(), version('esphome').encode(), Path(__file__).read_bytes(),
                                       *[path.read_bytes() for path in sorted((ROOT / 'fonts').iterdir()) if path.is_file()]])).hexdigest()
    stamp = work / 'made.txt'

    def left():
        return asked + hashlib.sha256(b'\0'.join(path.read_bytes() for path in made)).hexdigest()
    if stamp.is_file() and all(path.is_file() for path in made) and stamp.read_text() == left():
        return
    # Looks and features add fonts of their own. ESPHome merges a board's font packages, rather than this assuming every
    # font lives in the shared core.
    from esphome.components.packages import merge_config
    font_config = {}
    for text in board.fonts:
        font_config = merge_config(font_config, yaml.load(text, Loader=FontLoader))
    fonts = extended(font_config['font'])
    folder = (ROOT / profile.entry).parent
    for font in fonts:
        for part in [font] + font.get('extras', []):  # the hearts come from a font of their own (firmware 0.36.0+)
            part['file'] = str(folder / part['file'])
    # The core's pictures (the Tessera mark on the start screen and as the home key) through ESPHome's own image
    # conversion, like the fonts.
    images = copy.deepcopy(board.images)
    for image in images:
        image['file'] = str(folder / image['file'])
    project = {
        'esphome': {'name': 'wasm-ui', 'build_path': str(work / 'build')},
        'host': {},
        'display': [{'platform': 'sdl', 'id': 'host_display', 'dimensions': {'width': 720, 'height': 720}}],
        'font': fonts,
        'image': images,
        'lvgl': {'id': 'screen_lvgl', 'displays': ['host_display'], 'default_font': board.lvgl['default_font'],
                 'theme': board.lvgl['theme'], 'style_definitions': board.lvgl['style_definitions'], 'pages': [board.lvgl['home']]},
    }
    config = work / 'host.yaml'
    config.write_text(yaml.safe_dump(project, sort_keys=False, allow_unicode=True))
    subprocess.run([sys.executable, '-m', 'esphome', 'compile', str(config), '--only-generate'], check=True)
    src = (work / 'build/src/main.cpp').read_text()

    # Keep ESPHome's font renderer itself, including its bitmap stride and baseline
    # calculations. Only its unused hardware includes are replaced for the host.
    esp = Path(esphome.__file__).parent
    font_h = (esp / 'components/font/font.h').read_text()
    font_cpp = (esp / 'components/font/font.cpp').read_text()
    helpers = (esp / 'core/helpers.h').read_text()
    # ESPHome's view of an array the font keeps its glyphs in. Since 2026.11 the class has a second parameter (whether
    # it owns its array) with a specialisation after it; the font uses the plain one, which is the first of the two.
    vector = re.search(r'template<typename T(?:, bool Owning = false)?> class ConstVector \{.*?\n\};', helpers, re.S)
    if not vector:
        sys.exit("ESPHome's core/helpers.h has no ConstVector in a form the preview's generator knows "
                 '(web/wasm/generate_host_ui.py): read the class there and take it as the font needs it')
    vector = vector[0]
    font_h = re.sub(r'#include "esphome/[^\n]+\n', '', font_h)
    font_cpp = re.sub(r'#include "esphome/[^\n]+\n', '', font_cpp)
    (OUT / 'font.h').write_text('#include <cstdint>\n#include <cstring>\n#include <cstddef>\n#include <algorithm>\n'
                              '#define USE_LVGL_FONT\nnamespace esphome {\n' + vector + '\n}\n' + font_h)
    (OUT / 'font.cpp').write_text('#include "../../../components/smart_display/host_shims.h"\n' + font_cpp)

    arrays = re.findall(r'(?:alignas\([^\n]+\) )?static constexpr uint8_t \w+\[\] PROGMEM = \{.*?\};', src, re.S)
    # An image's pixels are arrays too: keep them apart, and describe each to LVGL as Image::get_lv_image_dsc() does.
    # Since ESPHome 2026.11 the constructor ends with the byte order of RGB565 (big_endian), false as LVGL reads it,
    # which is the order the descriptor below names.
    pictures = re.findall(r'new\((\w+)\) image::Image\((\w+), (\d+), (\d+), image::IMAGE_TYPE_(\w+), image::TRANSPARENCY_(\w+)'
                          r'(?:, (true|false))?\);', src)
    if len(pictures) != len(images) or any((kind, alpha, big) not in (('RGB565', 'ALPHA_CHANNEL', ''), ('RGB565', 'ALPHA_CHANNEL', 'false'))
                                           for *_, kind, alpha, big in pictures):
        raise RuntimeError('ESPHome image codegen changed: check the image descriptors')
    picture_data = {data for _, data, *_ in pictures}
    picture_arrays = [a for a in arrays if re.search(r'uint8_t (\w+)\[\]', a)[1] in picture_data]
    arrays = [a for a in arrays if a not in picture_arrays]
    # A font's glyph table: `static const font::Glyph x[] = {...};` until ESPHome 2026.9, constexpr and in PROGMEM
    # since 2026.11.
    glyphs = re.findall(r'static (?:const|constexpr) font::Glyph \w+\[\](?: PROGMEM)? = \{.*?\};', src, re.S)
    constructors = re.findall(r'new\((\w+)\) font::Font\(([^;]+)\);', src)
    if len(constructors) != len(fonts) or len(glyphs) != len(fonts) or len(arrays) != len(fonts):
        raise RuntimeError('ESPHome font codegen changed: check arrays and constructors')
    font_data = ['// Generated by ESPHome from packages/core.yaml; do not edit.', '// The glyphs, each with the place of its pixels in the profile\'s font pack (web/src/wasm/fonts).', '#include "../font.h"', 'using namespace esphome;']
    # The pixels are no part of the binary but a file of their own (web/src/wasm/fonts): they are nine tenths of it all,
    # and a glass needs those of its own profile alone. A glyph and a picture say where theirs start in that file, and
    # take_fonts() turns the places into addresses once the browser handed the file over.
    pack, places = bytearray(), {}
    for array in arrays + picture_arrays:
        pack.extend(bytes(-len(pack) % 4))
        places[re.search(r'uint8_t (\w+)\[\]', array)[1]] = len(pack)
        pack.extend(int(value, 0) for value in re.findall(r'0x[0-9a-fA-F]+|\d+', array[array.index('{'):]))
    PACKS.mkdir(parents=True, exist_ok=True)
    (PACKS / f'{profile.key}.bin').write_bytes(pack)

    def placed(table):
        table = re.sub(r'static (?:const|constexpr) (font::Glyph \w+\[\])(?: PROGMEM)?', r'static \1', table)
        return re.sub(r'\((\w+) \+ (\d+)\)', lambda at: f'PACKED({places[at[1]] + int(at[2])})', table)
    font_data.extend(placed(table) for table in glyphs)
    font_data.extend(f'static font::Font font_{name}({args});\nstatic const lv_font_t *{name} = font_{name}.get_lv_font();' for name, args in constructors)
    for name, data, width, height, *_ in pictures:
        font_data.append(f'static lv_image_dsc_t dsc_{name} = {{{{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, '
                         f'.w = {width}, .h = {height}, .stride = {int(width) * 2}}}, {int(width) * 2 * int(height)}, PACKED({places[data]})}};\n'
                         f'static const lv_image_dsc_t *{name} = &dsc_{name};')
    tables = [re.search(r'font::Glyph (\w+)\[\]', table)[1] for table in glyphs]
    font_data += [f'static const size_t font_pack_size = {len(pack)};',
                  'static void take_fonts(const uint8_t *pack) {',
                  *[f'  for (auto &glyph : {table}) glyph.data = pack + reinterpret_cast<uintptr_t>(glyph.data);' for table in tables],
                  *[f'  dsc_{name}.data = pack + reinterpret_cast<uintptr_t>(dsc_{name}.data);' for name, *_ in pictures], '}']
    # The fonts by their name, for the letters of a screen's theme (web/wasm/theme_fonts.h).
    font_data += ['static const lv_font_t **text_font(const char *name) {',
                  *[f'  if (!strcmp(name, "{name}")) return &{name};' for name, _ in constructors], '  return nullptr;', '}']
    (out / 'fonts.h').write_text('\n'.join(font_data) + '\n')

    start = src.index('new(_lv_theme_style_obj_main_default)')
    end = src.index('screen_lvgl->set_page_wrap', start)
    styles = src[start:end]
    # Since ESPHome 2026.11 the LVGL component itself is made between the theme's styles and the style definitions: its
    # construction, its registration with the application and the byte order of its display. They are a screen's
    # display, which the host replaces (firmware_preview.cpp), so they stay out; every other line is a style's.
    styles = re.sub(r'^[ \t]*(?:new\(screen_lvgl\) |screen_lvgl->|App\.register_component_\(screen_lvgl,)[^\n]*\n', '',
                    styles, flags=re.M)
    others = [line.strip() for line in styles.splitlines()
              if line.strip() and not re.match(r'(?:lv_style_\w+|new\(\w+\) lv_style_t)\(', line.strip())]
    if others:
        raise RuntimeError('ESPHome style codegen changed: the styles hold other code, ' + '; '.join(others[:3]))
    style_names = re.findall(r'new\((\w+)\) lv_style_t\(\);', styles)
    styles = re.sub(r'new\((\w+)\) lv_style_t\(\);', '', styles)
    start = src.index('lv_obj_add_style(home_page->obj', end)
    # The final object is page_next's chevron; the next statements wire the
    # display/input transport, which belongs to the host.
    end = src.index('lv_label_set_text(', src.index('page_next = lv_obj_create', start))
    end = src.index(';', end) + 1
    setup = src[start:end].replace('home_page->obj', 'root')
    setup = re.sub(r'^\s*#line[^\n]*\n', '\n', setup, flags=re.M)
    objects = re.findall(r'(\w+) = lv_\w+_create\(', setup)
    if not all(name in objects for name in KEPT_WIDGETS) or 'tile1' in objects or re.search(r'\bscreen_lvgl\b|\bApp\.', setup):
        raise RuntimeError('ESPHome widget codegen changed: check the home page objects')
    # An id of the YAML as the host's code names it: a font or a picture by its LVGL object, any other by itself.
    def host(line):
        return re.sub(r'id\((\w+)\)(?:->get_lv_(?:font|image_dsc)\(\))?', r'\1', line)
    # Font assignments in current ESPHome use LVGL's proxy; the host calls LVGL
    # directly, so use the very same Font object's get_lv_font() above.
    output = ['// Generated from the firmware YAML by ESPHome. No host tile renderer.', '#include "fonts.h"',
              *[f'static lv_style_t storage_{n}; static lv_style_t *{n} = &storage_{n};' for n in style_names],
              *[f'static lv_obj_t *{n};' for n in objects],
              'static void setup_firmware_ui(lv_obj_t *root) {', styles, setup, '}',
              'static void setup_firmware_cells() {', *map(host, board.cards), '}',
              'static void bind_firmware_ui() {', *map(host, board.boot),
              'lv_obj_remove_flag(lv_screen_active(), LV_OBJ_FLAG_CLICKABLE);',
              'lv_obj_remove_flag(tile_scroll, LV_OBJ_FLAG_CLICKABLE);', '}']
    (out / 'ui.h').write_text('\n'.join(line.rstrip() for line in '\n'.join(output).splitlines()) + '\n')
    stamp.write_text(left())
    print('Generated firmware UI, translations and all', len(fonts), 'ESPHome fonts')


if __name__ == '__main__':
    expected = re.search(r'FROM ghcr.io/esphome/esphome:(\d+\.\d+\.\d+)', (ROOT / 'screen_manager/Dockerfile').read_text())[1]
    if version('esphome') != expected:
        raise SystemExit(f'Use ESPHome {expected}, matching the add-on, to regenerate the preview.')
    made = variants()
    # What an earlier build left of profiles that are no more.
    for folder in [path for path in OUT.iterdir() if (path / 'ui.h').is_file()]:
        if folder.name not in {profile.key for profile in made}:
            shutil.rmtree(folder)
    for pack in PACKS.glob('*.bin'):
        if pack.stem not in {profile.key for profile in made}:
            pack.unlink()
    for profile in made:
        generate(profile)
    # Every language, one chosen while the preview runs (preview_language): the editor shows the screens' own.
    (OUT / 'text.h').write_text('#include <string>\n' + screen_text_gen.host_definitions())
    lines = ['// Generated firmware profile dispatch.', '#include "font.h"',
             '// A glyph\'s or a picture\'s place in its profile\'s font pack, until take_fonts() makes it an address.',
             '#define PACKED(place) (reinterpret_cast<const uint8_t *>(uintptr_t(place)))',
             'struct FirmwareUi { lv_obj_t *room, *time, *prev, *next, *number; void (*bind)(); void (*cells)(); };',
             'struct FirmwareProfile { const char *key; const char *look; int dpi; size_t fonts; void (*take_fonts)(const uint8_t *); FirmwareUi (*setup)(lv_obj_t *); const lv_font_t **(*text_font)(const char *); };']
    for profile in made:
        lines += [f'namespace profile_{profile.key} {{', f'#include "{profile.key}/ui.h"',
                  'static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }', '}']
    lines += ['static const FirmwareProfile firmware_profiles[] = {',
              *[f'{{"{p.key}", "{p.look}", {p.dpi}, profile_{p.key}::font_pack_size, profile_{p.key}::take_fonts, profile_{p.key}::setup, profile_{p.key}::text_font}},' for p in made], '};']
    (OUT / 'profiles.h').write_text('\n'.join(lines) + '\n')
