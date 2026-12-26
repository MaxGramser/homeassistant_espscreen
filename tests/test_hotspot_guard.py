"""A screen's fallback hotspot takes no firmware (components/smart_display/hotspot_guard.py)."""
import importlib.util
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('hotspot_guard', ROOT / 'components/smart_display/hotspot_guard.py')
guard = importlib.util.module_from_spec(spec)
spec.loader.exec_module(guard)

OWN, WEB = {'platform': 'esphome', 'password': 'x'}, {'platform': 'web_server'}


class Upload(unittest.TestCase):
    def left(self, **config):
        guard.drop_upload(config)
        return config.get('ota')

    def test_the_portals_upload_goes_and_the_screens_own_stays(self):
        self.assertEqual(self.left(captive_portal={}, ota=[OWN, WEB]), [OWN])
        self.assertEqual(self.left(captive_portal={}, ota=[WEB, OWN, WEB]), [OWN])

    def test_a_web_server_of_the_persons_own_keeps_its_page(self):
        self.assertEqual(self.left(captive_portal={}, web_server={}, ota=[OWN, WEB]), [OWN, WEB])

    def test_nothing_to_do(self):
        self.assertEqual(self.left(ota=[OWN]), [OWN])
        self.assertIsNone(self.left(captive_portal={}))


if __name__ == '__main__':
    unittest.main()
