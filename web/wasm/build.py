"""Build the browser platform adapter with pinned LVGL/ArduinoJson dependencies."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolchain
from toolchain import CACHE, ROOT, run

toolchain.prepare()
if not shutil.which('em++'):
    raise SystemExit('Emscripten is required; activate emsdk before building the preview.')
toolchain.check_compiler()
toolchain.check_lvgl()
lvgl = toolchain.lvgl()
toolchain.arduino_json()
run([sys.executable, ROOT / 'web/wasm/generate_host_ui.py'])
run([sys.executable, ROOT / 'web/wasm/generate_image_decoder.py'])
run([sys.executable, ROOT / 'web/wasm/generate_renderer_manifest.py', ROOT])
# LVGL's objects are kept between builds in a folder named by what they are compiled from and as: LVGL's version and its
# configuration, the compiler, and the defines (toolchain.defines(): the flags without the folders, which differ from one
# checkout to the next and change no object). A new LVGL or a changed define builds them anew. Both tiers link the same.
flags = toolchain.flags()
key = hashlib.sha256(b'\0'.join([toolchain.LVGL_VERSION.encode(), (ROOT / 'web/wasm/lv_conf.h').read_bytes(),
                                 subprocess.check_output(['emcc', '--version']),
                                 ' '.join(toolchain.defines()).encode()])).hexdigest()[:16]
objects = CACHE / f'wasm-{key}'
objects.mkdir(exist_ok=True)


def compile_c(path):
    obj = objects / (str(path.relative_to(lvgl)).replace('/', '_') + '.o')
    if not obj.exists() or path.stat().st_mtime > obj.stat().st_mtime:
        run(['emcc', *flags, '-c', path, '-o', obj])
    return obj


COMPONENT, GENERATED = ROOT / 'components/smart_display', ROOT / 'web/wasm/generated'
EXPORTS = ['fonts', 'init', 'receive', 'next_action', 'action_response', 'time', 'touch', 'cancel', 'render', 'frame', 'page', 'diagnostics', 'layout',
           'next_image', 'image_buffer', 'image_ready', 'pictures', 'card', 'card_builds', 'dark', 'language',
           'settings', 'extras', 'settings_controls', 'next_setting', 'keep_pages',
           'plugin', 'plugin_abi', 'show', 'still', 'cards', 'glass', 'inks', 'saver']


def sources(tier):
    """What a tier's preview is made of beside LVGL: the host's adapter, ESPHome's font and picture code, and the
    component's files, its modules' as its screens have them."""
    units = [unit for name in toolchain.preview_modules(tier) for unit in toolchain.modules().units_of(name)]
    return [ROOT / 'web/wasm/firmware_preview.cpp', GENERATED / 'font.cpp',
            GENERATED / 'image/bmp_decoder.cpp', GENERATED / 'image/image_decoder.cpp',
            *[COMPONENT / f'{name}.cpp' for name in ('kit', 'page_receiver', 'picture_loader', 'media_library', 'tile_panel', 'clock_tile', 'energy_view',
                                                     'calendar_view', 'meter_view', 'button_view', 'weather_view', 'cover_view', 'climate_view', 'graph_tile',
                                                     'vacuum_view', 'spot_view', 'spot_modes', 'settings_screen', 'plugin_host', 'plugin_parts', 'dissolve',
                                                     'screen_hooks')],
            *[path for unit in units for path in [COMPONENT / f'module_{unit}.cpp'] if path.is_file()]]


def compile_cpp(job):
    tier, path = job
    obj = objects / f'{tier}-{path.stem}.o'
    run(['em++', *toolchain.flags(tier), '-std=c++17', '-c', path, '-o', obj])
    return tier, obj


with ThreadPoolExecutor(max_workers=4) as pool:
    shared = list(pool.map(compile_c, sorted((lvgl / 'src').rglob('*.c'))))
    made = list(pool.map(compile_cpp, [(tier, path) for tier in toolchain.TIERS for path in sources(tier)]))
out = ROOT / 'web/src/wasm'
out.mkdir(exist_ok=True)
for tier, name in toolchain.TIERS.items():
    # MAIN_MODULE=1: a main module that keeps every symbol, so a plugin's module finds LVGL, the plugin API and the C++
    # library in it, whatever it calls. The browser writes a plugin's module into the preview's own file system (FS) and
    # loads it from there (loadDynamicLibrary): the editor fetched the bytes itself, once for every preview on the page.
    run(['em++', '-O2', *shared, *[obj for built_for, obj in made if built_for == tier], '-sWASM=1', '-sASSERTIONS=1',
         '-sSTACK_SIZE=1048576', '-sALLOW_MEMORY_GROWTH=1', '-sMAIN_MODULE=1',
         '-sEXPORTED_FUNCTIONS=' + json.dumps(['_preview_' + export for export in EXPORTS]),
         '-sEXPORTED_RUNTIME_METHODS=["ccall","HEAPU8","loadDynamicLibrary","FS"]',
         '-sINCOMING_MODULE_JS_API=["wasmBinary","locateFile","instantiateWasm"]',
         '-sENVIRONMENT=web,node', '-sMODULARIZE=1', '-sEXPORT_ES6=1', '-o', out / f'{name}.js'])
