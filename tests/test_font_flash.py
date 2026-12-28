"""The fonts that stay in the flash (components/smart_display/font_flash.py): which builds, and what the linker is told."""
import importlib.util
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('font_flash', ROOT / 'components/smart_display/font_flash.py')
font_flash = importlib.util.module_from_spec(spec)
spec.loader.exec_module(font_flash)


def config(**more):
    return {'esp32': {'framework': {'advanced': {'execute_from_psram': True}}}, 'font': [{}], 'lvgl': [{}], **more}


class Builds(unittest.TestCase):
    def test_only_a_firmware_that_runs_from_psram(self):
        self.assertTrue(font_flash.wanted(config()))
        self.assertFalse(font_flash.wanted(config(esp32={'framework': {'advanced': {'execute_from_psram': False}}})))
        self.assertFalse(font_flash.wanted(config(esp32=None)))
        self.assertFalse(font_flash.wanted(config(font=None)))
        self.assertFalse(font_flash.wanted(config(lvgl=None)))


class Linker(unittest.TestCase):
    def test_each_array_by_its_whole_name(self):
        """uint8_t_id_1 must not take uint8_t_id_12 along, an image: the length in front and the end of the name decide."""
        patterns = re.findall(r'\*\((\S+)\)', font_flash.script(['uint8_t_id_3', 'uint8_t_id_12']))
        self.assertEqual(patterns, ['.rodata.*12uint8_t_id_3', '.rodata.*13uint8_t_id_12'])

    def test_the_addresses_are_the_firmwares_own(self):
        header = (ROOT / 'components/smart_display/glyph_flash.h').read_text()
        first, last = (int(v, 16) for v in re.search(r'FIRST = (0x\w+), LAST = (0x\w+)', header).groups())
        self.assertEqual((font_flash.ORIGIN, font_flash.ORIGIN + font_flash.LENGTH), (first, last))
        # Below what ESP-IDF's bootloader loads (esp_image_format.c, should_load), and never 0, which esptool drops.
        self.assertGreater(first, 0)
        self.assertLessEqual(last, 0x10000000)

    def test_the_script_goes_in_front_of_esp_idfs_own(self):
        text = font_flash.cmake(['uint8_t_id_3'])
        self.assertIn('BEFORE PRIVATE', text)
        self.assertIn('.rodata.*12uint8_t_id_3', text)
        self.assertNotIn('{{', text)


if __name__ == '__main__':
    unittest.main()
