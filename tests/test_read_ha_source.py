"""Reading Home Assistant's actions from its source, in both styles it registers them (tools/read_ha_source.py).

Until 2026.11 a component registers its actions by SERVICE constants in __init__.py; from 2026.12 by the members of a
StrEnum in const.py, imported in services.py. Both read the same, so an older release can still be read. A name that
does not resolve stops the reader: it would otherwise read as an action Home Assistant no longer has."""
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import read_ha_source  # noqa: E402

CONSTANTS = {
    'const.py': 'DOMAIN = "heater"\nSERVICE_SET_MODE: Final = "set_mode"\n',
    '__init__.py': '''
from homeassistant.const import SERVICE_TURN_ON
from .const import DOMAIN, SERVICE_SET_MODE, HeaterEntityFeature
def setup(hass, component):
    component.async_register_entity_service(SERVICE_TURN_ON, None, "on", [HeaterEntityFeature.ON])
    component.async_register_entity_service(SERVICE_SET_MODE, {}, "mode", [HeaterEntityFeature.A | HeaterEntityFeature.B])
    component.async_register_entity_service("toggle", None, "toggle")
    hass.services.async_register(DOMAIN, "reload", reload)
''',
}
ENUM = {
    # SET_MODE of another enum in the same file is another text: the class has to count, not the member alone.
    'const.py': '''
from enum import StrEnum
DOMAIN = "heater"
TURN_ON = "wrong"
class HeaterService(StrEnum):
    """Services."""
    TURN_ON = "turn_on"
    SET_MODE: Final = "set_mode"
    TOGGLE = "toggle"
    RELOAD = "reload"
class HeaterServiceArgument(StrEnum, metaclass=Something):
    SET_MODE = "mode"
''',
    'services.py': '''
from .const import DOMAIN, HeaterEntityFeature, HeaterService
def setup(hass, component):
    component.async_register_entity_service(HeaterService.TURN_ON, None, "on", [HeaterEntityFeature.ON])
    component.async_register_entity_service(HeaterService.SET_MODE, {}, "mode",
        required_features=[HeaterEntityFeature.A | HeaterEntityFeature.B])
    component.async_register_entity_service(HeaterService.TOGGLE, None, "toggle")
    hass.services.async_register(DOMAIN, HeaterService.RELOAD, reload)
''',
}
WANTED = {'turn_on': [['ON']], 'set_mode': [['A', 'B']], 'toggle': [], 'reload': []}


class Actions(unittest.TestCase):
    def read(self, files, others=None):
        with tempfile.TemporaryDirectory() as temporary:
            components = Path(temporary)
            for domain, sources in {'heater': files, **(others or {})}.items():
                (components / domain).mkdir()
                for name, text in sources.items():
                    (components / domain / name).write_text(text)
            return read_ha_source.registered_actions(components / 'heater', {'SERVICE_TURN_ON': 'turn_on'}, components)

    def test_constants_and_enum_members_read_the_same(self):
        self.assertEqual(self.read(CONSTANTS), WANTED)
        self.assertEqual(self.read(ENUM), WANTED)

    def test_members_from_another_component_renamed_or_through_their_module(self):
        for imported, name in {'from homeassistant.components.other.const import OtherService': 'OtherService.GO',
                               'from homeassistant.components.other import OtherService as Theirs': 'Theirs.GO',
                               'from homeassistant.components.other import const': 'const.OtherService.GO',
                               'from .helpers import OwnService as Mine': 'Mine.GO.value'}.items():
            with self.subTest(imported):
                found = self.read({'services.py': f'{imported}\ncomponent.async_register_entity_service({name}, None, "go")\n',
                                   'helpers.py': 'class OwnService(enum.StrEnum):\n    GO = "go"\n'},
                                  {'other': {'const.py': 'class OtherService(StrEnum):\n    GO = "go"\n', '__init__.py': ''}})
                self.assertEqual(found, {'go': []})

    def test_a_name_that_does_not_resolve_stops_it(self):
        with self.assertRaises(SystemExit) as stopped:
            self.read({'services.py': 'component.async_register_entity_service(Unknown.GO, None, "go")\n'})
        self.assertIn('heater/services.py:1', str(stopped.exception))


if __name__ == '__main__':
    unittest.main()
