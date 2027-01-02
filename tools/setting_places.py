#!/usr/bin/env python3
"""Write components/smart_display/setting_places.h: where each setting of a screen is seen, from the one table the app
keeps (SETTING_PLACES in screen_manager/app/core/settings.py, docs/SETTINGS.md "Where a setting is seen").

    python3 tools/setting_places.py            # write the header
    python3 tools/setting_places.py --check    # 1 when it is behind the table (tests/test_setting_places.py)
"""
import ast
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent.parent
TABLE, HEADER = ROOT / 'screen_manager/app/core/settings.py', ROOT / 'components/smart_display/setting_places.h'
PLACES = {'both': 'BOTH', 'screen': 'SCREEN', 'home': 'HOME', 'home_with_code': 'HOME_WITH_CODE'}


def table():
    """Read without importing the app, which needs its packages."""
    for node in ast.parse(TABLE.read_text()).body:
        if isinstance(node, ast.Assign) and node.targets[0].id == 'SETTING_PLACES':
            return ast.literal_eval(node.value)
    raise SystemExit('SETTING_PLACES is not in ' + str(TABLE))


def header():
    lines = [f'constexpr Place {key} = Place::{PLACES[place]};' for key, place in table().items()]
    return '''#pragma once
// Where each setting is seen: written by tools/setting_places.py from SETTING_PLACES in
// screen_manager/app/core/settings.py. Change it there (docs/SETTINGS.md, "Where a setting is seen").
// tests/test_setting_places.py.
#include <cstdint>

namespace setting_places {
enum class Place : uint8_t {
  BOTH,            // on the screen's own settings page and in Tessera
  SCREEN,          // on the screen alone
  HOME,            // in Tessera alone: the screen has no row for it
  HOME_WITH_CODE,  // both, until the screen has a code (docs/LOCK.md): then in Tessera alone
};

// Whether the screen's own settings page may show it. `code`: the screen has one.
constexpr bool on_glass(Place place, bool code) {
  return place != Place::HOME && !(place == Place::HOME_WITH_CODE && code);
}

''' + '\n'.join(lines) + '\n}  // namespace setting_places\n'


if __name__ == '__main__':
    if '--check' in sys.argv:
        sys.exit(0 if HEADER.is_file() and HEADER.read_text() == header() else 1)
    HEADER.write_text(header())
