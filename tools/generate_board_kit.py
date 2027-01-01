"""Write screen_manager/app/board_kit/: what of this repository the app needs beside itself for a board someone made
themselves (docs/OWN_BOARDS.md).

The app's image holds only screen_manager/, so what a board file is read with stands there as a copy: Tessera's parts and
boards (packages/), the catalog, the fonts whose heights count, the firmware's table of modules, the tools that work a
board's shape out, and board_helper/, the guide and the examples of the package a maker downloads. A copy of a file is
the same object to Git, so it takes no room in the history. Never change a file there: change the original and run this;
`--check` (tools/check.sh, tests/test_own_boards.py) fails when the two differ.

    python3 tools/generate_board_kit.py [--check]
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KIT = ROOT / 'screen_manager/app/board_kit'
PATTERNS = ('packages/core.yaml', 'packages/boards/*.yaml', 'packages/hardware/**/*.yaml', 'packages/features/*.yaml',
            'packages/looks/**/*.yaml', 'boards.yaml', 'fonts/Roboto-*.ttf', 'fonts/Roboto-OFL.txt',
            'fonts/materialdesignicons-webfont.ttf', 'fonts/MDI-LICENSE.txt',
            'components/smart_display/modules.py', 'tools/own_board.py', 'tools/profiles.py', 'tools/font_metrics.py',
            'tools/generate_board_shapes.py', 'tools/propose_grid.py', 'board_helper/**/*')


def wanted():
    """{path in the kit: bytes}; a board only tried out on this machine (lab-*, not in Git) stays here."""
    return {path.relative_to(ROOT): path.read_bytes() for pattern in PATTERNS for path in sorted(ROOT.glob(pattern))
            if path.is_file() and not path.name.startswith(('lab-', '.DS_Store')) and '__pycache__' not in path.parts}


def there():
    return {path.relative_to(KIT): path.read_bytes() for path in sorted(KIT.rglob('*'))
            if path.is_file() and '__pycache__' not in path.parts and path.name != '.DS_Store'}


def main():
    new, old = wanted(), there()
    differ = sorted(str(path) for path in {*new, *old} if new.get(path) != old.get(path))
    if '--check' in sys.argv:
        if differ:
            print('screen_manager/app/board_kit is out of date, run tools/generate_board_kit.py: ' + ', '.join(differ[:8]))
            return 1
        print(f'screen_manager/app/board_kit matches ({len(new)} files)')
        return 0
    for path in old.keys() - new.keys():
        (KIT / path).unlink()
    for path, data in new.items():
        if old.get(path) != data:
            (KIT / path).parent.mkdir(parents=True, exist_ok=True)
            (KIT / path).write_bytes(data)
    print(f'wrote {len(differ)} of {len(new)} files in {KIT.relative_to(ROOT)}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
