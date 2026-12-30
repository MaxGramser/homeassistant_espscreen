"""The energy card's numbers against Home Assistant's own rules, on moments read from a real Home Assistant.

The fixtures are energy/get_prefs and the states of the sensors they name, read from the bench Home Assistant with a
fake house wired into its Energy settings (tests/fixtures/energy/*.json). The expected values are what Home Assistant's
frontend computes for its own live view (hui-power-sankey-card.ts _computePowerData)."""
import json
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import energy_flow  # noqa: E402

FIXTURES = ROOT / 'tests/fixtures/energy'


def load(key):
    data = json.loads((FIXTURES / f'{key}.json').read_text())
    return data['prefs'], data['states']


class PowerFromState(unittest.TestCase):
    def test_si_prefix(self):
        self.assertEqual(energy_flow.power_w({'state': '2.4', 'attributes': {'unit_of_measurement': 'kW'}}), 2400)
        self.assertEqual(energy_flow.power_w({'state': '1200', 'attributes': {'unit_of_measurement': 'W'}}), 1200)
        self.assertAlmostEqual(energy_flow.power_w({'state': '500', 'attributes': {'unit_of_measurement': 'mW'}}), 0.5)

    def test_no_number(self):
        for state in ('unavailable', 'unknown', '', 'nan'):
            self.assertIsNone(energy_flow.power_w({'state': state, 'attributes': {}}))
        self.assertIsNone(energy_flow.power_w(None))


class Split(unittest.TestCase):
    def check(self, key, **expected):
        m = energy_flow.moment(*load(key))
        for name, value in expected.items():
            self.assertAlmostEqual(getattr(m, name), value, places=3, msg=f'{key}: {name}')
        return m

    def test_noon_solar_charges_and_exports(self):
        m = self.check('full-noon', solar=5200, to_grid=1200, to_battery=1500, home=2500,
                       solar_to_home=2500, solar_to_grid=1200, solar_to_battery=1500, grid_to_home=0, soc=64)
        self.assertTrue(m.has_solar and m.has_grid and m.has_battery)

    def test_evening_battery_and_grid(self):
        self.check('full-evening', home=2550, battery_to_home=2100, grid_to_home=450, solar_to_home=0)

    def test_cheap_night_grid_charges_the_battery(self):
        self.check('full-cheap_night', home=800, grid_to_battery=3000, grid_to_home=800)

    def test_battery_sells_to_the_grid(self):
        self.check('full-sell_peak', home=800, battery_to_home=800, battery_to_grid=3200)

    def test_nothing_flows(self):
        self.check('full-quiet', home=0, grid_to_home=0, solar_to_home=0, battery_to_home=0)

    def test_solar_without_battery(self):
        m = self.check('solar-solar_noon', home=900, solar_to_home=900, solar_to_grid=2200)
        self.assertFalse(m.has_battery)
        self.assertIsNone(m.soc)

    def test_grid_only(self):
        m = self.check('grid-flat_evening', home=640, grid_to_home=640)
        self.assertFalse(m.has_solar or m.has_battery)

    def test_two_arrays_two_sensor_grid_inverted_battery(self):
        # Home Assistant turns the two grid sensors and the inverted battery sensor into one stat_rate each, and one
        # array reports kW: 3.1 kW + 2.4 kW of sun.
        self.check('odd-two_arrays', solar=5500, to_grid=2900, to_battery=900, home=1700,
                   solar_to_home=1700, solar_to_grid=2900, solar_to_battery=900)

    def test_grid_power_list_before_2026_3(self):
        # Home Assistant 2025.12 to 2026.2 kept a grid's power sensors in `power` (GitHub discussion #104: the grid
        # was missing). Its frontend added them up per direction, and so does the card.
        prefs, states = load('full-evening')
        prefs = json.loads(json.dumps(prefs))
        grid = next(s for s in prefs['energy_sources'] if s['type'] == 'grid')
        rate = grid.pop('stat_rate')
        grid['power'] = [{'stat_rate': rate}]
        legacy = energy_flow.moment(prefs, states)
        self.assertTrue(legacy.has_grid)
        self.assertAlmostEqual(legacy.grid_to_home, 450, places=3)
        self.assertEqual(legacy.grid_entity, rate)
        self.assertIn(rate, energy_flow.related_entities(prefs))
        self.assertTrue(energy_flow.has_power({'energy_sources': [{'type': 'grid', 'power': [{'stat_rate': rate}]}]}))


class Sums(unittest.TestCase):
    """A source with several power sensors opens their sum, as Home Assistant's "Power sources" graph (GitHub #180)."""
    def test_two_arrays_open_their_sum(self):
        prefs, states = load('odd-two_arrays')
        m = energy_flow.moment(prefs, states)
        self.assertEqual(m.solar_entity, energy_flow.SUMS['solar'])
        self.assertEqual(len(energy_flow.sums(prefs)[m.solar_entity]), 2)
        x = energy_flow.payload(prefs, states)
        self.assertEqual(x['e'][0], energy_flow.SUMS['solar'])
        self.assertEqual(x['u'][0], ['5500', 'W'])  # 3.1 kW + 2.4 kW of sun
        self.assertNotIn(x['e'][1], energy_flow.SUMS.values())  # one grid sensor: that sensor itself

    def test_two_grid_connections_sum_signed(self):
        prefs = {'energy_sources': [{'type': 'grid', 'stat_rate': 'sensor.a'}, {'type': 'grid', 'stat_rate': 'sensor.b'}]}
        states = {'sensor.a': {'state': '1.2', 'attributes': {'unit_of_measurement': 'kW'}},
                  'sensor.b': {'state': '-300', 'attributes': {'unit_of_measurement': 'W'}}}
        self.assertEqual(energy_flow.moment(prefs, states).grid_entity, energy_flow.SUMS['grid'])
        self.assertEqual(energy_flow.payload(prefs, states)['u'][1], ['900', 'W'])

    def test_summed_changes(self):
        a = [(0, 100.0), (10, 200.0), (30, None)]
        b = [(5, 50.0), (20, -40.0)]
        self.assertEqual(energy_flow.summed_changes([a, b]),
                         [(0, 100.0), (5, 150.0), (10, 250.0), (20, 160.0), (30, -40.0)])
        self.assertEqual(energy_flow.summed_changes([[(0, None)]]), [(0, None)])

    def test_summed_rows(self):
        rows = energy_flow.summed_rows([[{'start': 0, 'mean': 1.0}, {'start': 3600, 'mean': 2.0}],
                                        [{'start': 3600, 'mean': 3.0}, {'start': 7200, 'mean': None}]])
        self.assertEqual(rows, [{'start': 0, 'mean': 1.0}, {'start': 3600, 'mean': 5.0}])

    def test_scale(self):
        self.assertEqual(energy_flow.scale({'state': '1', 'attributes': {'unit_of_measurement': 'kW'}}), 1000)
        self.assertEqual(energy_flow.scale(None), 1.0)


class Devices(unittest.TestCase):
    def test_biggest_first_names_and_icons_from_home_assistant(self):
        m = energy_flow.moment(*load('full-busy'))
        self.assertEqual([d.watts for d in m.devices], sorted((d.watts for d in m.devices), reverse=True))
        self.assertEqual(m.devices[0].name, 'EV')  # the display name in the Energy settings
        self.assertEqual(m.devices[0].icon, 'mdi:car-electric')
        self.assertIn('Heat Pump Power', [d.name for d in m.devices])  # else the sensor's own name
        self.assertEqual(len(m.devices), 7)  # the office draws nothing

    def test_nested_devices_are_not_counted_twice(self):
        prefs, states = load('full-busy')
        before = {d.name: d.watts for d in energy_flow.moment(prefs, states).devices}
        prefs = json.loads(json.dumps(prefs))
        dishwasher = next(d for d in prefs['device_consumption'] if 'dishwasher' in d['stat_rate'])
        oven = next(d for d in prefs['device_consumption'] if 'oven' in d['stat_rate'])
        inner, outer = sorted((dishwasher, oven), key=lambda d: energy_flow.power_w(states[d['stat_rate']]))
        inner['included_in_stat'] = outer['stat_consumption']
        after = {d.entity_id: d.watts for d in energy_flow.moment(prefs, states).devices}
        power = lambda d: energy_flow.power_w(states[d['stat_rate']])
        self.assertAlmostEqual(after[inner['stat_rate']], power(inner))
        self.assertAlmostEqual(after.get(outer['stat_rate'], 0), power(outer) - power(inner))
        self.assertAlmostEqual(sum(before.values()) - sum(after.values()), power(inner))

    @staticmethod
    def house(*devices):
        """Devices as (name, W or None without a power sensor, the device it is behind) and their states."""
        listed, states = [], {}
        for name, watts, behind in devices:
            d = {'stat_consumption': f'e.{name}'}
            if watts is not None:
                d['stat_rate'] = f's.{name}'
                states[d['stat_rate']] = {'state': str(watts), 'attributes': {'unit_of_measurement': 'W'}}
            if behind:
                d['included_in_stat'] = f'e.{behind}'
            listed.append(d)
        return {'device_consumption': listed}, states

    def split(self, home, *devices):
        own, other = energy_flow._house_devices(*self.house(*devices), home)
        return {d['stat_rate'][2:]: watts for _, d, watts in own}, other

    def test_a_panel_is_its_own_power_beside_the_device_behind_it(self):
        # GitHub #632: 100 W with 30 W behind it is 70 W and 30 W, at any depth, as Home Assistant lists them.
        self.assertEqual(self.split(100, ('panel', 100, None), ('device', 30, 'panel')), ({'panel': 70, 'device': 30}, 0))
        self.assertEqual(self.split(100, ('panel', 100, None), ('group', 60, 'panel'), ('a', 25, 'group'), ('b', 5, 'group')),
                         ({'panel': 40, 'group': 30, 'a': 25, 'b': 5}, 0))
        # The biggest first goes by that own power.
        prefs, states = self.house(('panel', 100, None), ('device', 80, 'panel'))
        self.assertEqual([d.entity_id for d in energy_flow.devices(prefs, states, 100)], ['s.device', 's.panel'])

    def test_what_a_chain_of_devices_may_hold(self):
        # A device behind one without a power sensor belongs to the next one up; with none, to the house.
        self.assertEqual(self.split(100, ('panel', 100, None), ('kitchen', None, 'panel'), ('kettle', 30, 'kitchen')),
                         ({'panel': 70, 'kettle': 30}, 0))
        self.assertEqual(self.split(100, ('kitchen', None, None), ('kettle', 30, 'kitchen'), ('lamp', 20, 'gone')),
                         ({'kettle': 30, 'lamp': 20}, 0))
        # Sensors that do not agree never give a panel less than nothing.
        self.assertEqual(self.split(100, ('panel', 20, None), ('device', 30, 'panel')), ({'device': 30}, 0))
        # A sensor without a number takes nothing from its panel.
        self.assertEqual(self.split(100, ('panel', 50, None), ('lamp', 'unavailable', 'panel')), ({'panel': 50}, 0))
        # A small one counts in Other, once, wherever it is.
        self.assertEqual(self.split(5000, ('panel', 1500, None), ('clock', 2, 'panel'), ('led', 1, 'clock')),
                         ({'panel': 1498}, 2))
        # A chain that runs in a circle ends.
        self.assertEqual(self.split(100, ('a', 30, 'b'), ('b', 50, 'a'), ('c', 10, 'c')), ({'b': 20, 'c': 10}, 0))

    def test_the_parts_add_up_to_what_the_panels_measure(self):
        prefs, states = self.house(('panel', 1500, None), ('heater', 1000, 'panel'), ('led', 1, 'heater'), ('kettle', 2000, None))
        prefs['energy_sources'] = [{'type': 'grid', 'stat_rate': 's.grid'}]
        states['s.grid'] = {'state': '5000', 'attributes': {'unit_of_measurement': 'W'}}
        x = energy_flow.payload(prefs, states)
        # What the screen works out as untracked is the house less every device and Other.
        self.assertAlmostEqual(sum(d['w'] for d in x['d']) + x.get('o', 0), 3500)

    def test_related_entities(self):
        prefs, _ = load('full-noon')
        related = energy_flow.related_entities(prefs)
        self.assertIn('sensor.p1_meter_power', related)
        self.assertIn('sensor.battery_state_of_charge', related)
        self.assertIn('sensor.heat_pump_power', related)
        self.assertTrue(energy_flow.has_power(prefs))
        self.assertFalse(energy_flow.has_power({'energy_sources': [{'type': 'grid', 'stat_energy_from': 'x'}]}))


class WhatTheCardKeeps(unittest.TestCase):
    def test_the_widths_it_measured_are_in_psram(self):
        """Every new number adds one, up to 256 for each card on a kept page: 10 KB that an ESP32-S3 has not to spare
        inside the chip (measured on a SenseCAP Indicator, 2026-12-28)."""
        text = (ROOT / 'components/smart_display/energy_flow.h').read_text()
        self.assertIn('roomy::Allocator<std::pair<const std::string, int>>', text)
        self.assertNotIn('unordered_map<std::string, int>>', text)
        self.assertIn('view.widths->size() > 256', text)

    def test_its_lists_are_in_psram(self):
        """The drawing is made anew at every value, and its words alone ask 1.5 KB at once: an ESP32-S3 short of the
        memory inside the chip started over there (GitHub #631). tests/test_energy_card.cpp counts the requests."""
        card = (ROOT / 'components/smart_display/energy_card.h').read_text()
        self.assertIn('using List = roomy::List<T>;', card)
        self.assertNotIn('std::vector', card)
        flow = (ROOT / 'components/smart_display/energy_flow.h').read_text()
        self.assertEqual(re.findall(r'std::vector<(\w+)>', flow), ['uint8_t'])

if __name__ == '__main__':
    unittest.main()


class Wire(unittest.TestCase):
    """What a screen gets (energy_flow.payload), in the form page_receiver.cpp reads."""
    def test_busy_house(self):
        prefs, states = load('full-busy')
        x = energy_flow.payload(prefs, states, lambda icon: 'F0B6C' if icon == 'mdi:car-electric' else None)
        m = energy_flow.moment(prefs, states)
        self.assertEqual(x['h'], 7)
        self.assertEqual(len(x['p']), 6)
        self.assertEqual(len(x['f']), 7)
        self.assertAlmostEqual(x['p'][5], round(m.home, 1))
        # The biggest eight at most, in the order of the Energy settings as Home Assistant shows them, the rest as one
        # number; each with the sensor's own state and unit.
        listed = [d['stat_rate'] for d in prefs['device_consumption']]
        order = [listed.index(d['e']) for d in x['d']]
        self.assertEqual(order, sorted(order))
        self.assertLessEqual(len(x['d']), energy_flow.SENT_DEVICES)
        for d in x['d']:
            self.assertEqual(d['s'], states[d['e']]['state'])
            self.assertTrue(d['n'])
        self.assertEqual(len(x['u']), 3)
        self.assertEqual(x['u'][1][0], states[x['e'][1]]['state'])

    def test_a_device_goes_by_the_label_the_app_worked_out(self):
        # The app names the devices by their power sensors as Home Assistant's live view does (energy_history.labels,
        # with the registries this module has not); the name in the Energy settings stays the fallback.
        prefs, states = load('full-busy')
        first = energy_flow.payload(prefs, states)['d'][0]
        x = energy_flow.payload(prefs, states, labels={first['e']: 'Kitchen plug'})
        self.assertEqual(next(d for d in x['d'] if d['e'] == first['e'])['n'], 'Kitchen plug')

    def test_tiny_devices_are_other_not_untracked(self):
        # Under 0.1 % of the house a device has no place of its own, but Home Assistant's sankey counts it in "Other"
        # (common/sankey.ts): it travels in `o`, so what the screen works out as untracked is only what nothing measures.
        prefs, states = load('full-busy')
        prefs, states = json.loads(json.dumps(prefs)), json.loads(json.dumps(states))
        m = energy_flow.moment(prefs, states)
        tiny = next(d for d in prefs['device_consumption'] if d['stat_rate'] in states and d['stat_rate'] not in {dv.entity_id for dv in m.devices[:1]})
        states[tiny['stat_rate']]['state'] = str(m.home * 0.0005)
        states[tiny['stat_rate']]['attributes']['unit_of_measurement'] = 'W'
        x = energy_flow.payload(prefs, states)
        self.assertNotIn(tiny['stat_rate'], [d['e'] for d in x['d']])
        self.assertAlmostEqual(x['o'], round(m.home * 0.0005, 1), places=1)

    def test_no_settings(self):
        x = energy_flow.payload({}, {})
        self.assertEqual(x['h'], 0)
        self.assertNotIn('d', x)
        self.assertNotIn('e', x)

    def test_fits_a_message(self):
        # Eight devices with long names and every sensor stays far below what a state message may carry.
        prefs, states = load('full-busy')
        x = energy_flow.payload(prefs, states)
        self.assertLess(len(json.dumps(x, separators=(',', ':'))), 1500)


class EditorParity(unittest.TestCase):
    """The editor offers the energy card where the firmware draws its diagram: the same least room in both."""
    def test_least_room(self):
        import re
        firmware = (ROOT / 'components/smart_display/energy_card.h').read_text()
        editor = (ROOT / 'web/src/model/ui-scale.ts').read_text()
        found = dict(re.findall(r'(MIN_\w+_MM\w*) = (\d+)', firmware))
        ts = re.search(r'ENERGY_MIN_MM = \{ width: (\d+), compact: (\d+), standard: (\d+) \}', editor)
        self.assertIsNotNone(ts, 'ui-scale.ts states ENERGY_MIN_MM as { width, compact, standard }')
        self.assertEqual((found['MIN_WIDTH_MM'], found['MIN_HEIGHT_MM_COMPACT'], found['MIN_HEIGHT_MM_STANDARD']), ts.groups(),
                         'energy_card.h and ui-scale.ts ENERGY_MIN_MM name the same least room: change both')


class Layout(unittest.TestCase):
    """The energy card in a layout: a card of the screen's own, for firmware 0.47.0 and newer, with no face of its own."""
    def test_gate_and_options(self):
        import core
        layout = core.validate_layout({'title': 'House', 'tiles': [
            {'entity': 'screen.energy', 'name': '', 'options': {'size': 'square', 'display': 'standard', 'sub': 'none'}}]})
        self.assertEqual(core.min_firmware(layout), core.ENERGY_MIN_FIRMWARE)
        self.assertEqual(layout['tiles'][0]['options'], {'size': 'square'})
        self.assertEqual(core.builtin_name('screen.energy', core.english), 'Energy')

    def test_flow_choice(self):
        # How the card shows power along a line (catalogue/screen.yaml `energy`): the energy card's own, dots the default
        # and never stored, so a layout without it means what it always meant.
        import core
        self.assertEqual(core.ENERGY_FLOWS, ('dots', 'lines'))
        tiles = lambda options, entity='screen.energy': core.validate_layout({'title': 'House', 'tiles': [
            {'entity': entity, 'name': '', 'options': {'size': 'square', **options}}]})['tiles'][0]['options']
        self.assertEqual(tiles({'flow': 'lines'}), {'size': 'square', 'flow': 'lines'})
        self.assertEqual(tiles({'flow': 'dots'}), {'size': 'square'})
        self.assertEqual(tiles({'flow': 'lines'}, 'screen.clock'), {'size': 'square'})
        with self.assertRaises(ValueError):
            tiles({'flow': 'sparks'})

    def test_message_carries_the_house(self):
        import core
        prefs, states = load('full-noon')
        tile = {'entity': 'screen.energy', 'name': '', 'options': {'size': 'square'}}
        message = core.state_message(0, tile, states, core.extras(tile, states, energy=prefs))
        self.assertEqual(message['x']['h'], 7)
        self.assertEqual(message['name'], 'Energy')


class Charge(unittest.TestCase):
    """The batteries' charge as Home Assistant's distribution card combines it: weighted by usable capacity."""
    def prefs(self, *capacities):
        return {'energy_sources': [{'type': 'battery', 'stat_rate': f'sensor.b{i}_power', 'stat_soc': f'sensor.b{i}_soc',
                                    **({'capacity': c} if c is not None else {})} for i, c in enumerate(capacities)]}

    def states(self, *socs):
        return {f'sensor.b{i}_soc': {'state': str(v), 'attributes': {'unit_of_measurement': '%'}} for i, v in enumerate(socs)}

    def test_weighted(self):
        self.assertAlmostEqual(energy_flow.moment(self.prefs(10, 5), self.states(90, 30)).soc, 70)

    def test_without_capacity_the_mean(self):
        self.assertAlmostEqual(energy_flow.moment(self.prefs(10, None), self.states(90, 30)).soc, 60)
        self.assertAlmostEqual(energy_flow.moment(self.prefs(None, None), self.states(90, 30)).soc, 60)

    def test_home_name(self):
        x = energy_flow.payload(self.prefs(None), self.states(50), home_name='Our house')
        self.assertEqual(x['n'], 'Our house')
