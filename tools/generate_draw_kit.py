"""Write screen_manager/app/draw_kit/: what of this repository the app needs beside itself to build a plugin's module for
the editor's preview (docs/EMULATOR_ARCHITECTURE.md, "Drawing a plugin on this machine").

It is the build itself (web/wasm/build_plugin.py and what it is made of) and the headers a plugin's code can include,
each at its own place, so the build runs there as it runs here and its modules carry the same number
(toolchain.plugin_abi). app_kit.py: how a kit is kept. Never change a file there: change the original and run this.

    python3 tools/generate_draw_kit.py [--check]
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import app_kit  # noqa: E402
from app_kit import ROOT  # noqa: E402

sys.path.insert(0, str(ROOT / 'web/wasm'))
import toolchain  # noqa: E402

KIT = ROOT / 'screen_manager/app/draw_kit'
# The build, and the three files its flags are read from: the largest board, the modules, the pinned compiler.
FILES = ('web/wasm/build_plugin.py', 'web/wasm/plugin_wiring.py', 'web/wasm/toolchain.py', 'screen_manager/app/boards.json',
         'components/smart_display/modules.py', '.github/workflows/preview.yml')


def wanted():
    headers = toolchain.reached([ROOT / 'web/wasm/lv_conf.h', *(path for path in (ROOT / 'web/wasm/host_include').rglob('*')
                                                                if path.is_file())])
    return app_kit.copies({*headers, *(ROOT / name for name in FILES)})


def there():
    return app_kit.there(KIT)


if __name__ == '__main__':
    raise SystemExit(app_kit.main(KIT, wanted(), 'generate_draw_kit.py'))
