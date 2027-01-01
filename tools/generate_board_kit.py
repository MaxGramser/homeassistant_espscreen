"""Write screen_manager/app/board_kit/: what of this repository the app needs beside itself for a board someone made
themselves (docs/OWN_BOARDS.md).

The app's image holds only screen_manager/, so what a board file is read with stands there as a copy: Tessera's parts and
boards (packages/), the catalog, the fonts whose heights count, the firmware's table of modules, the tools that work a
board's shape out, and board_helper/, the guide and the examples of the package a maker downloads (app_kit.py: how a kit
is kept). Never change a file there: change the original and run this.

    python3 tools/generate_board_kit.py [--check]
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import app_kit  # noqa: E402
from app_kit import ROOT  # noqa: E402

KIT = ROOT / 'screen_manager/app/board_kit'
PATTERNS = ('packages/core.yaml', 'packages/boards/*.yaml', 'packages/hardware/**/*.yaml', 'packages/features/*.yaml',
            'packages/looks/**/*.yaml', 'boards.yaml', 'fonts/Roboto-*.ttf', 'fonts/Roboto-OFL.txt',
            'fonts/materialdesignicons-webfont.ttf', 'fonts/MDI-LICENSE.txt',
            'components/smart_display/modules.py', 'tools/own_board.py', 'tools/profiles.py', 'tools/font_metrics.py',
            'tools/generate_board_shapes.py', 'tools/propose_grid.py', 'board_helper/**/*')


def wanted():
    return app_kit.copies(path for pattern in PATTERNS for path in ROOT.glob(pattern))


def there():
    return app_kit.there(KIT)


if __name__ == '__main__':
    raise SystemExit(app_kit.main(KIT, wanted(), 'generate_board_kit.py'))
