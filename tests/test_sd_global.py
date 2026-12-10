"""The component's globals with a constructor are defined in one unit (components/smart_display/sd_global.h).

As `inline` variables they made every unit that includes runtime_tiles.h carry guarded start-up code for all of them,
about 3.5 KB a unit (25 KB on the CYD on 2026-12-09). These tests keep it at one: a header declares such a global with
SD_GLOBAL, never `inline`, and every unit of the component that reaches one says SD_GLOBALS_ELSEWHERE before its first
include, so only main.cpp (and the preview's adapter, and a test) defines them.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMPONENT = ROOT / 'components/smart_display'
INCLUDE = re.compile(r'^\s*#include "([^"]+)"', re.M)
# A namespace-scope `inline` variable of a type that runs code at start-up or at exit.
INLINE_OBJECT = re.compile(
    r'^\s*inline (?:static )?(?:const )?std::(?:string|vector|function|map|deque|set|shared_ptr|unique_ptr|array<std::string)\b'
    r'[^(;]*?[\s*&]\w+\s*(?:;|=|\{|,)', re.M)


def closure(path, seen=None):
    """The component's own headers `path` includes, directly or through another one."""
    seen = set() if seen is None else seen
    for name in INCLUDE.findall(path.read_text()):
        header = COMPONENT / name
        if header.is_file() and header not in seen:
            seen.add(header)
            closure(header, seen)
    return seen


# A plugin's own units include plugin_api.h (and plugin_sound.h) and what they include, and say nothing of SD_GLOBALS_ELSEWHERE: a global of
# those headers declared with SD_GLOBAL would be defined again in every plugin, which then fails to link. They keep
# `inline` (docs/PLUGINS.md: a plugin builds against the headers of the firmware it runs on).
PLUGIN_HEADERS = set()
for _header in ('plugin_api.h', 'plugin_sound.h'):
    PLUGIN_HEADERS |= {COMPONENT / _header} | closure(COMPONENT / _header)


class SdGlobal(unittest.TestCase):
    def test_what_a_plugin_includes_has_no_sd_global(self):
        found = sorted(h.name for h in PLUGIN_HEADERS if 'SD_GLOBAL ' in h.read_text())
        self.assertEqual(found, [], 'a plugin would define these globals a second time: keep them inline')

    def test_no_header_declares_an_inline_global_with_a_constructor(self):
        found = []
        for header in sorted(set(COMPONENT.glob('*.h')) - PLUGIN_HEADERS):
            for match in INLINE_OBJECT.finditer(header.read_text()):
                found.append(f'{header.name}: {match.group(0).strip()}')
        self.assertEqual(found, [], 'declare these with SD_GLOBAL (sd_global.h), or make them constexpr')

    def test_every_other_unit_declares_them_only(self):
        missing = []
        for unit in sorted(COMPONENT.glob('*.cpp')):
            if not any('SD_GLOBAL ' in header.read_text() for header in closure(unit)):
                continue
            text = unit.read_text()
            define = text.find('#define SD_GLOBALS_ELSEWHERE')
            first = re.search(r'^\s*#\s*(include|if)', text, re.M)
            if define < 0 or (first and first.start() < define):
                missing.append(unit.name)
        self.assertEqual(missing, [], 'these units define the globals a second time: #define SD_GLOBALS_ELSEWHERE first')

    def test_the_units_that_define_them_do_not_say_elsewhere(self):
        for owner in (ROOT / 'web/wasm/firmware_preview.cpp',):
            self.assertNotIn('SD_GLOBALS_ELSEWHERE', owner.read_text(), owner)
        self.assertIn('#define SD_GLOBAL extern', (COMPONENT / 'sd_global.h').read_text())


if __name__ == '__main__':
    unittest.main()
