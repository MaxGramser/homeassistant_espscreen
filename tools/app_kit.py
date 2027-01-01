"""What of this repository the app carries beside itself: a kit, a folder of copies in screen_manager/app.

The app's image holds only screen_manager/, so a file of another folder that the app needs stands there as a copy. A copy
is the same object to Git and takes no room in the history. A file is changed where it belongs and never in the kit;
`--check` (tools/check.sh) fails when the two differ. What is in a kit is its generator's to say
(generate_board_kit.py, generate_draw_kit.py).
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def copies(paths):
    """{path in the kit: bytes}; a board only tried out on this machine (lab-*, not in Git) stays here."""
    return {path.relative_to(ROOT): path.read_bytes() for path in sorted(paths)
            if path.is_file() and not path.name.startswith(('lab-', '.DS_Store')) and '__pycache__' not in path.parts}


def there(kit):
    return {path.relative_to(kit): path.read_bytes() for path in sorted(kit.rglob('*'))
            if path.is_file() and '__pycache__' not in path.parts and path.name != '.DS_Store'}


def main(kit, new, tool):
    old, name = there(kit), kit.relative_to(ROOT)
    differ = sorted(str(path) for path in {*new, *old} if new.get(path) != old.get(path))
    if '--check' in sys.argv:
        if differ:
            print(f'{name} is out of date, run tools/{tool}: ' + ', '.join(differ[:8]))
            return 1
        print(f'{name} matches ({len(new)} files)')
        return 0
    for path in old.keys() - new.keys():
        (kit / path).unlink()
    for path, data in new.items():
        if old.get(path) != data:
            (kit / path).parent.mkdir(parents=True, exist_ok=True)
            (kit / path).write_bytes(data)
    print(f'wrote {len(differ)} of {len(new)} files in {name}')
    return 0
