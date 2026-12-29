"""The network entered on the hotspot's page survives an update (components/smart_display/wifi_keep.h).

When the copy is taken is proven by tests/test_wifi_keep.cpp. Here: the mark of the YAML's networks, and that ESPHome's
own key is still made the way wifi_keep.cpp reads it."""
import importlib.util
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMPONENT = ROOT / 'components' / 'smart_display'
_spec = importlib.util.spec_from_file_location('wifi_keep_hash', COMPONENT / 'wifi_keep_hash.py')
_module = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_module)
mark = _module.mark


class TheMark(unittest.TestCase):
    HOME = {'ssid': 'Home', 'password': 'secret'}

    def test_changes_with_a_network_or_a_password_only(self):
        self.assertEqual(mark([self.HOME]), mark([dict(self.HOME, priority=2)]))
        for other in ([dict(self.HOME, ssid='Upstairs')], [dict(self.HOME, password='other')],
                      [self.HOME, {'ssid': 'Guest'}], [{'ssid': 'Homes', 'password': 'ecret'}], []):
            self.assertNotEqual(mark([self.HOME]), mark(other))

    def test_fits_the_firmware(self):
        self.assertLess(mark([self.HOME]), 2 ** 32)


class TheKey(unittest.TestCase):
    # glass: a screen whose network was entered on the hotspot's page is back on that network after an update.
    def test_is_esphomes_own(self):
        try:
            import esphome
        except ImportError:
            self.skipTest('needs ESPHome')
        source = (Path(esphome.__file__).parent / 'components' / 'wifi' / 'wifi_component.cpp').read_text()
        self.assertIn('this->has_sta() ? App.get_config_version_hash() : 88491487UL', source)
        self.assertIn('make_preference<wifi::SavedWifiSettings>(hash, true)', source)


if __name__ == '__main__':
    unittest.main()
