"""The start of the Guition JC8012P4A1 V2's and V3's touch chip (components/gsl3680_v3), against a chip that is played.

The driver is compiled as it is, without ESPHome: tests/fixtures/gsl3680_start.cpp stands in for the bus, the pins and
the clock. Its chip takes the start every screen had, the other one (GitHub #52, jtenniswood/espcontrol #2166), or both.
"""
import os
import shlex
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMPONENT = ROOT / 'components/gsl3680_v3'


class Gsl3680StartTest(unittest.TestCase):
    def test_start(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            header = (COMPONENT / 'gsl3680.h').read_text().splitlines()
            (folder / 'driver.h').write_text('\n'.join(
                line for line in header if not line.startswith('#include "esphome/')) + '\n')
            source = (COMPONENT / 'gsl3680.cpp').read_text()
            self.assertIn('#include "gsl3680.h"', source)
            (folder / 'driver.cpp').write_text(source.replace('#include "gsl3680.h"', '#include "driver.h"', 1))
            subprocess.run(shlex.split(os.environ.get('CXX', 'c++')) + [
                '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers', '-Wno-sign-compare',
                '-I', temp, '-I', str(COMPONENT), str(ROOT / 'tests/fixtures/gsl3680_start.cpp'),
                '-o', str(folder / 'start')], check=True)
            subprocess.run([str(folder / 'start')], check=True)


if __name__ == '__main__':
    unittest.main()
