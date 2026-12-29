"""A screen without plugins compiles none of the plugin code (docs/PLUGINS.md, "What it costs"). The bench and the
editor's preview always have plugins, so neither shows code that fell outside the guard of a file: it breaks the build
of every screen that has none."""
import os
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


if __name__ == '__main__':
    unittest.main()
