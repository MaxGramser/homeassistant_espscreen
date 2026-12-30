"""What only a build of another kind would show of the plugin code.

A screen without plugins compiles none of the plugin code (docs/PLUGINS.md, "What it costs"). The bench and the
editor's preview always have plugins, so neither shows code that fell outside the guard of a file: it breaks the build
of every screen that has none."""
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

COMPONENT = Path(__file__).resolve().parents[1] / 'components' / 'smart_display'
# What it compiles without a plugin is the plain card and the hello that names the API; the firmware's own build checks it.
WITH_AN_ELSE = {'plugin_host.cpp'}


class WithoutPlugins(unittest.TestCase):
    def test_nothing_of_a_plugin_file_is_left_without_plugins(self):
        compiler = shutil.which(os.environ.get('CXX', 'clang++')) or shutil.which('g++')
        if not compiler:
            self.skipTest('needs a C++ compiler')
        files = [p for p in sorted(COMPONENT.glob('*.cpp')) if '#ifdef USE_TESSERA_PLUGINS' in p.read_text() and p.name not in WITH_AN_ELSE]
        self.assertTrue(files)
        with tempfile.TemporaryDirectory() as folder:
            defines = Path(folder) / 'esphome' / 'core' / 'defines.h'
            defines.parent.mkdir(parents=True)
            defines.write_text('')  # as ESPHome writes it for a screen without plugins, as far as this file asks
            for path in files:
                with self.subTest(path.name):
                    left = subprocess.run([compiler, '-std=c++20', '-E', '-P', '-I', folder, str(path)], capture_output=True, text=True)
                    self.assertEqual(left.returncode, 0, left.stderr[-2000:])
                    self.assertEqual(left.stdout.strip()[:300], '', f'{path.name} compiles this for a screen without plugins')

    def test_every_tone_has_a_place_in_a_note(self):
        """The note on a plugin's word or block (plugin_note.h) has three bits for what it wears: a role, a hue or one of
        six tones. A seventh tone would be read back as a role."""
        tones = re.search(r'enum class Tone : uint8_t \{([^}]*)\}', (COMPONENT / 'plugin_api.h').read_text())[1].split(',')
        first = int(re.search(r'TONE = (\d+)', (COMPONENT / 'plugin_note.h').read_text())[1])
        self.assertLessEqual(first + len(tones), 8, 'widen `wears` in plugin_note.h before adding this tone')


if __name__ == '__main__':
    unittest.main()
