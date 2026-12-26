"""A prebuilt firmware's passport: screen_manager/app/passport.py writes what components/smart_display/passport.h reads."""
import base64
import importlib.util
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import passport  # noqa: E402

_spec = importlib.util.spec_from_file_location('wifi_keep_hash', ROOT / 'components/smart_display/wifi_keep_hash.py')
wifi_keep_hash = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(wifi_keep_hash)

SCREEN = dict(name='keuken', friendly_name='Küche 🍳', wifi_ssid='Home', wifi_password='secret',
              api_key=base64.b64encode(bytes(range(32))).decode(), ota_password='ota-secret',
              hotspot_ssid='Tessera Keuken', hotspot_password='hotspot-secret', language='nl', upright=True)


def image(partitions=((0x9000, 0x2000), (0xB000, 0x1000), (0x10000, 0x3C0000))):
    data = bytearray(b'\xff' * 0x20000)
    for number, (start, size) in enumerate(partitions):
        data[0x8000 + 32 * number:0x8000 + 32 * number + 12] = struct.pack('<2sBBII', b'\xaa\x50', 1, 2, start, size)
    return bytes(data)


class ThePassport(unittest.TestCase):
    @unittest.skipUnless(shutil.which('c++'), 'needs a C++ compiler')
    def test_the_firmware_reads_what_the_app_writes(self):
        with tempfile.TemporaryDirectory() as folder:
            block, program = Path(folder) / 'block', Path(folder) / 'test'
            block.write_bytes(passport.block(**SCREEN))
            subprocess.run(['c++', '-std=c++20', '-fsanitize=address,undefined', '-I', str(ROOT),
                            str(ROOT / 'tests/test_passport.cpp'), '-o', str(program)], check=True)
            subprocess.run([str(program), str(block)], check=True)

    def test_the_mark_is_the_one_a_build_of_the_yaml_makes(self):
        self.assertEqual(passport.wifi_mark('Home', 'gehéim'), wifi_keep_hash.mark([{'ssid': 'Home', 'password': 'gehéim'}]))
        self.assertEqual(passport.wifi_mark('Open', ''), wifi_keep_hash.mark([{'ssid': 'Open'}]))

    def test_a_value_the_firmware_would_refuse_is_said_here(self):
        for field, value in (('wifi_ssid', ''), ('wifi_ssid', 'x' * 33), ('hotspot_password', 'short'), ('name', ''),
                             ('api_key', base64.b64encode(b'short').decode())):
            with self.assertRaises(ValueError):
                passport.block(**{**SCREEN, field: value})


class TheImage(unittest.TestCase):
    def test_only_the_block_changes(self):
        before, block = image(), passport.block(**SCREEN)
        after = passport.fill(before, block)
        self.assertEqual(len(after), len(before))
        self.assertEqual(after[0xC000:0xD000], block)
        self.assertEqual(after[:0xC000] + after[0xD000:], before[:0xC000] + before[0xD000:])

    def test_a_place_that_is_taken_is_refused(self):
        block = passport.block(**SCREEN)
        for bad in (image(((0x9000, 0x5000),)), passport.fill(image(), block), b'\xff' * 0x20000):
            with self.assertRaises(ValueError):
                passport.fill(bad, block)


if __name__ == '__main__':
    unittest.main()
