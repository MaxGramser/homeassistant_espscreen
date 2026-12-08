"""The energy history's numbers against Home Assistant's own rules (docs/ENERGY_HISTORY.md).

The Energy settings are the bench's (tests/fixtures/energy/full-noon.json); the statistics are made up per bucket. The
expected values are what Home Assistant's frontend computes: inferConsumption of data/energy.ts for the split of a
period, its devices graphs for a device less the devices inside it, getSuggestedPeriod for the length of a bucket."""
import json
import sys
import unittest
from datetime import datetime, timezone
from pathlib import Path
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import energy_history as eh  # noqa: E402

AMS = ZoneInfo('Europe/Amsterdam')
PREFS = json.loads((ROOT / 'tests/fixtures/energy/full-noon.json').read_text())['prefs']


def at(*args, tz=AMS):
    return datetime(*args, tzinfo=tz)


class TheWindow(unittest.TestCase):
    def test_yesterday_has_24_hours_from_local_midnight(self):
        w = eh.window('day', 1, at(2026, 12, 6, 10, 8), AMS)
        self.assertEqual(w.start, at(2026, 12, 5))
        self.assertEqual(len(w.starts), 24)
        self.assertEqual(w.period, 'hour')
        self.assertEqual(w.now_index, -1)
        self.assertEqual(w.offset, 3600)

    def test_today_knows_the_hour_that_holds_now(self):
        w = eh.window('day', 0, at(2026, 12, 6, 10, 8), AMS)
        self.assertEqual(w.now_index, 10)

    def test_a_day_with_a_clock_change(self):
        self.assertEqual(len(eh.window('day', 0, at(2026, 3, 29, 12), AMS).starts), 23)
        self.assertEqual(len(eh.window('day', 0, at(2026, 10, 25, 12), AMS).starts), 25)

    def test_the_week_starts_on_monday(self):
        w = eh.window('week', 0, at(2026, 12, 6, 10), AMS)  # a Sunday
        self.assertEqual(w.start, at(2026, 11, 30))
        self.assertEqual(len(w.starts), 7)
        self.assertEqual(w.now_index, 6)
        self.assertEqual(w.period, 'day')

    def test_last_month_and_its_days(self):
        w = eh.window('month', 1, at(2026, 12, 6), AMS)
        self.assertEqual((w.start, w.end), (at(2026, 11, 1), at(2026, 12, 1)))
        self.assertEqual(len(w.starts), 30)
        self.assertEqual(eh.window('month', 10, at(2026, 12, 6), AMS).start, at(2026, 2, 1))
        self.assertEqual(len(eh.window('month', 10, at(2026, 12, 6), AMS).starts), 28)
        self.assertEqual(eh.window('month', 12, at(2026, 12, 6), AMS).start, at(2025, 12, 1))

    def test_a_year_is_twelve_months(self):
        w = eh.window('year', 1, at(2026, 12, 6), AMS)
        self.assertEqual(w.start, at(2025, 1, 1))
        self.assertEqual(len(w.starts), 12)
        self.assertEqual(w.period, 'month')

    def test_buckets_start_where_the_recorder_starts_its_rows(self):
        w = eh.window('week', 0, at(2026, 12, 6), AMS)
        self.assertEqual(w.starts[1], int(at(2026, 12, 1).timestamp()))


class InferConsumption(unittest.TestCase):
    """data/energy.ts inferConsumption, the cases its priority list names."""

    def test_solar_feeds_the_house_before_the_grid(self):
        f = eh.infer_consumption(from_grid=3, to_grid=2, solar=5, from_battery=0, to_battery=0)
        self.assertEqual((f['used_total'], f['used_solar'], f['used_grid'], f['solar_to_grid']), (6, 3, 3, 2))

    def test_the_battery_takes_solar_before_the_grid_does(self):
        f = eh.infer_consumption(from_grid=1, to_grid=1, solar=4, from_battery=0, to_battery=2)
        self.assertEqual((f['solar_to_battery'], f['solar_to_grid'], f['used_solar'], f['used_grid']), (2, 1, 1, 1))

    def test_grid_beyond_the_house_charges_the_battery(self):
        f = eh.infer_consumption(from_grid=5, to_grid=0, solar=0, from_battery=0, to_battery=3)
        self.assertEqual((f['used_total'], f['grid_to_battery'], f['used_grid']), (2, 3, 2))

    def test_the_battery_feeds_the_house_before_the_grid(self):
        f = eh.infer_consumption(from_grid=1, to_grid=0, solar=0, from_battery=2, to_battery=0)
        self.assertEqual((f['used_battery'], f['used_grid']), (2, 1))

    def test_negative_readings_count_as_none(self):
        f = eh.infer_consumption(from_grid=-1, to_grid=0, solar=-2, from_battery=0, to_battery=0)
        self.assertEqual(f['used_total'], 0)


class ComputeConsumptionSingle(unittest.TestCase):
    """data/energy.ts computeConsumptionSingle: a battery's measured flows are kept, the rest is estimated."""

    def test_measured_flows_stay_measured(self):
        f = eh.consumption_single(3.0, None, 2.0, 0.0, 0.0, {'grid_to_battery': 1.0, 'solar_to_battery': 0.5,
                                                            'battery_to_home': 0.8, 'battery_to_grid': 0.0})
        self.assertAlmostEqual(f['used_total'], 4.3)
        self.assertAlmostEqual(f['used_solar'], 1.5)
        self.assertAlmostEqual(f['used_battery'], 0.8)
        self.assertAlmostEqual(f['used_grid'], 2.0)
        self.assertAlmostEqual(f['grid_to_battery'], 1.0)
        self.assertAlmostEqual(f['solar_to_battery'], 0.5)

    def test_a_flow_without_its_meter_stays_out_of_the_house(self):
        # No export statistic: what the battery sent to the grid never passed a meter of the house.
        f = eh.consumption_single(1.0, None, None, 0.0, 0.0, {'grid_to_battery': 0.0, 'solar_to_battery': 0.0,
                                                             'battery_to_home': 0.5, 'battery_to_grid': 0.4})
        self.assertAlmostEqual(f['used_total'], 1.5)

    def test_a_battery_by_direction_is_measured(self):
        prefs = {'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.grid'},
                                    {'type': 'battery', 'stat_energy_to_home': 'sensor.b_home', 'stat_energy_from_grid': 'sensor.b_grid'}]}
        src = eh.sources(prefs)
        self.assertTrue(src.measured)
        self.assertEqual(src.flows['battery_to_home'], ['sensor.b_home'])
        w = eh.window('day', 1, at(2026, 12, 6, 10), AMS)
        data = eh.changes({'sensor.grid': rows(w, [1.0] * 24), 'sensor.b_home': rows(w, [0.5] * 24),
                           'sensor.b_grid': rows(w, [0.25] * 24)}, w)
        m = eh.message('usage', w, src, data)
        self.assertEqual(m['k'], ['battery', 'grid'])
        self.assertAlmostEqual(m['u'], 24 * (1.0 + 0.5 - 0.25), places=2)
        self.assertAlmostEqual(m['tot'][0], 24 * 0.5, places=2)
        self.assertAlmostEqual(m['tot'][1], 24 * 0.75, places=2)


class TheHomeMeter(unittest.TestCase):
    """A whole-home meter is the house's use where it has a reading; what no source explains is its own layer."""

    def test_the_home_meter_counts(self):
        prefs = {'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.grid'},
                                    {'type': 'home', 'stat_energy_to': 'sensor.home'}]}
        w = eh.window('day', 1, at(2026, 12, 6, 10), AMS)
        data = eh.changes({'sensor.grid': rows(w, [1.0] * 24), 'sensor.home': rows(w, [1.2] * 24)}, w)
        m = eh.message('usage', w, eh.sources(prefs), data)
        self.assertEqual(m['k'], ['grid', 'home'])
        self.assertAlmostEqual(m['u'], 24 * 1.2, places=2)
        self.assertAlmostEqual(m['s'][1][3], 0.2, places=3)


class TheScreenHoldsEveryLayer(unittest.TestCase):
    def test_the_most_layers_the_app_sends_fit_the_firmware(self):
        # page_receiver.cpp keeps MAX_SERIES layers and drops the rest: a house with the sun, a battery and a home
        # meter sends four, and the fourth (Home) once went missing on the glass.
        import re
        from pathlib import Path
        header = (Path(__file__).resolve().parents[1] / 'components/smart_display/energy_history.h').read_text()
        limit = int(re.search(r'MAX_SERIES = (\d+)', header).group(1))
        prefs = {'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.in', 'stat_energy_to': 'sensor.out'},
                                    {'type': 'solar', 'stat_energy_from': 'sensor.sun'},
                                    {'type': 'battery', 'stat_energy_from': 'sensor.b_out', 'stat_energy_to': 'sensor.b_in'},
                                    {'type': 'home', 'stat_energy_to': 'sensor.home'}]}
        w = eh.window('day', 1, at(2026, 12, 6, 10), AMS)
        data = eh.changes({stat: rows(w, [0.5] * 24) for stat in ('sensor.in', 'sensor.out', 'sensor.sun', 'sensor.b_out',
                                                                  'sensor.b_in', 'sensor.home')}, w)
        m = eh.message('usage', w, eh.sources(prefs), data)
        self.assertEqual(m['k'], ['solar', 'battery', 'grid', 'home'])
        self.assertLessEqual(len(m['k']), limit)


class TheTotal(unittest.TestCase):
    def test_summed_as_home_assistant_sums_it(self):
        # An hour that sent more out than came in (a meter's timing) lowers the day, as the usage graph's total does.
        prefs = {'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.in', 'stat_energy_to': 'sensor.out'},
                                    {'type': 'solar', 'stat_energy_from': 'sensor.sun'}]}
        w = eh.window('day', 1, at(2026, 12, 6, 10), AMS)
        data = eh.changes({'sensor.in': rows(w, [1.0] * 24), 'sensor.out': rows(w, [0.0] * 23 + [3.0]),
                           'sensor.sun': rows(w, [0.0] * 23 + [1.0])}, w)
        m = eh.message('usage', w, eh.sources(prefs), data)
        self.assertAlmostEqual(m['u'], 24 * 1.0 + 1.0 - 3.0, places=2)


class TheLabels(unittest.TestCase):
    """computeEnergyLabel (data/energy.ts): a device is named as Home Assistant's energy cards name it."""

    def prefs(self, *devices):
        return {'energy_sources': [], 'device_consumption': list(devices)}

    def test_the_device_name_before_the_sensor_name(self):
        src = eh.sources(self.prefs({'stat_consumption': 'sensor.washer_energy'}, {'stat_consumption': 'sensor.boiler', 'name': 'Boiler'}))
        states = {'sensor.washer_energy': {'attributes': {'friendly_name': 'Washer Energy'}},
                  'sensor.boiler': {'attributes': {'friendly_name': 'Boiler Total'}}}
        registry = {'sensor.washer_energy': {'device_id': 'w', 'original_name': 'Energy'}, 'sensor.boiler': {'device_id': 'b'}}
        devices = {'w': {'name': 'Washer'}, 'b': {'name': 'Plug', 'name_by_user': 'Boiler plug'}}
        got = eh.names(src, states, registry, devices)
        self.assertEqual(got['sensor.washer_energy']['name'], 'Washer')
        self.assertEqual(got['sensor.boiler']['name'], 'Boiler')

    def test_a_parent_device_goes_first(self):
        src = eh.sources(self.prefs({'stat_consumption': 'sensor.oven'}))
        registry = {'sensor.oven': {'device_id': 'o'}}
        devices = {'o': {'name': 'Oven', 'parent_device_id': 'k'}, 'k': {'name': 'Kitchen panel'}}
        got = eh.names(src, {'sensor.oven': {'attributes': {}}}, registry, devices)
        self.assertEqual(got['sensor.oven']['name'], 'Kitchen panel Oven')

    def test_two_sensors_of_one_device_add_their_own_names(self):
        src = eh.sources(self.prefs({'stat_consumption': 'sensor.a'}, {'stat_consumption': 'sensor.b'}))
        registry = {'sensor.a': {'device_id': 'd', 'original_name': 'Left'}, 'sensor.b': {'device_id': 'd', 'name': 'Right'}}
        got = eh.names(src, {'sensor.a': {}, 'sensor.b': {}}, registry, {'d': {'name': 'Twin plug'}})
        self.assertEqual([got['sensor.a']['name'], got['sensor.b']['name']], ['Twin plug Left', 'Twin plug Right'])

    def test_a_name_in_the_settings_never_gives_way(self):
        src = eh.sources(self.prefs({'stat_consumption': 'sensor.a', 'name': 'Dryer'}, {'stat_consumption': 'sensor.b'}))
        registry = {'sensor.b': {'device_id': 'd', 'original_name': 'Energy'}}
        got = eh.names(src, {'sensor.a': {}, 'sensor.b': {}}, registry, {'d': {'name': 'Dryer'}})
        self.assertEqual([got['sensor.a']['name'], got['sensor.b']['name']], ['Dryer', 'Dryer Energy'])

    def test_the_live_view_names_its_devices_by_their_power_sensors(self):
        # hui-power-sankey-card.ts asks computeEnergyDeviceLabels with "stat_rate": a plug's power sensor is named
        # after its device, not "Bathroom switch Power" as its friendly name has it.
        states = {'sensor.bath_power': {'attributes': {'friendly_name': 'Bathroom switch Power'}}}
        registry = {'sensor.bath_power': {'device_id': 'b', 'original_name': 'Power'}}
        got = eh.labels([('sensor.bath_power', None)], states, registry, {'b': {'name': 'Bathroom switch'}})
        self.assertEqual(got, {'sensor.bath_power': 'Bathroom switch'})

    def test_without_a_device_the_statistic_label(self):
        src = eh.sources(self.prefs({'stat_consumption': 'sensor.loose'}, {'stat_consumption': 'sensor.gone'},
                                    {'stat_consumption': 'external:meter'}))
        states = {'sensor.loose': {'attributes': {'friendly_name': 'Loose meter'}}}
        self.assertEqual(eh.unnamed_statistics(src, states), ['sensor.gone', 'external:meter'])
        got = eh.names(src, states, {}, {}, {'external:meter': {'name': 'Meter from outside'}})
        self.assertEqual([got[k]['name'] for k in ('sensor.loose', 'sensor.gone', 'external:meter')],
                         ['Loose meter', 'sensor.gone', 'Meter from outside'])


class Storage(unittest.TestCase):
    """The Storage tab: out above the line, in below it, the charge per bucket and of the moment (docs/ENERGY_HISTORY.md)."""

    def prefs(self, **battery):
        return {'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.in', 'stat_energy_to': 'sensor.out'},
                                   {'type': 'solar', 'stat_energy_from': 'sensor.sun'},
                                   {'type': 'battery', 'stat_energy_from': 'sensor.b_out', 'stat_energy_to': 'sensor.b_in',
                                    'stat_soc': 'sensor.b_soc', 'stat_rate': 'sensor.b_power', **battery}],
                'device_consumption': [{'stat_consumption': 'sensor.fridge'}]}

    def test_the_tabs_follow_the_house(self):
        self.assertEqual(eh.tabs(eh.sources(self.prefs())), eh.TAB_SOLAR | eh.TAB_STORAGE | eh.TAB_DEVICES)
        self.assertEqual(eh.tabs(eh.sources({'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.in'}]})), 0)

    def test_a_day_of_the_battery(self):
        src = eh.sources(self.prefs(capacity=10))
        w = eh.window('day', 0, at(2026, 12, 6, 14), AMS)
        hours = len(w.starts)
        sun = [0.0] * 9 + [1.5] * 6 + [0.0] * (hours - 15)
        b_in = [0.0] * 9 + [1.0] * 6 + [0.0] * (hours - 15)
        b_out = [0.4] * 7 + [0.0] * (hours - 7)
        data = eh.changes({'sensor.in': rows(w, [0.5] * hours), 'sensor.out': rows(w, [0.0] * hours), 'sensor.sun': rows(w, sun),
                           'sensor.b_in': rows(w, b_in), 'sensor.b_out': rows(w, b_out), 'sensor.fridge': rows(w, [0.05] * hours)}, w)
        charge = {'sensor.b_soc': [50.0] * hours}
        now = eh.charge_now(src, {'sensor.b_soc': {'state': '62'}, 'sensor.b_power': {'state': '-1.8', 'attributes': {'unit_of_measurement': 'kW'}}},
                            power_w=__import__('energy_flow').power_w)
        now['at'] = at(2026, 12, 6, 14).timestamp()
        m = eh.message('storage', w, src, data, charge=charge, now=now)
        self.assertEqual(m['k'], ['battery', 'charge'])
        self.assertEqual(m['tb'], eh.TAB_SOLAR | eh.TAB_STORAGE | eh.TAB_DEVICES)
        self.assertAlmostEqual(m['tot'][0], 7 * 0.4, places=2)
        self.assertAlmostEqual(m['tot'][1], 6 * 1.0, places=2)
        self.assertAlmostEqual(m['u'], 2.8, places=2)
        # What went in came from the sun (it made more than the house took while it charged), what went out to the house.
        self.assertAlmostEqual(m['sp'][0], 6.0, places=2)
        self.assertAlmostEqual(m['sp'][2], 2.8, places=2)
        self.assertEqual(m['sn'], 62.0)
        self.assertEqual(m['pw'], -1800)
        self.assertEqual(m['tf'], int(now['at'] + 0.38 * 10 / 1.8 * 3600))
        self.assertEqual(m['cap'], 10.0)
        self.assertEqual(m['sc'][0], 50.0)
        # This month holds now too, but when they are full is a word of the day, beside its percent.
        wm = eh.window('month', 0, at(2026, 12, 6, 14), AMS)
        days = len(wm.starts)
        mdata = eh.changes({k: rows(wm, [0.1] * days) for k in ('sensor.in', 'sensor.out', 'sensor.sun', 'sensor.b_in', 'sensor.b_out')}, wm)
        mm = eh.message('storage', wm, src, mdata, charge={}, now=now)
        self.assertEqual(mm['sn'], 62.0)
        self.assertNotIn('tf', mm)

    def test_a_capacity_sensor_in_wh(self):
        b = eh.Battery(capacity=4.0, capacity_entity='sensor.cap')
        self.assertEqual(eh.capacity(b, {'sensor.cap': {'state': '13500', 'attributes': {'unit_of_measurement': 'Wh'}}}), 13.5)
        self.assertIsNone(eh.capacity(b, {'sensor.cap': {'state': 'unavailable'}}))
        self.assertEqual(eh.capacity(eh.Battery(capacity=4.0), {}), 4.0)

    def test_several_batteries_weighed_by_capacity(self):
        self.assertAlmostEqual(eh.weighted([(80.0, 10.0), (20.0, 5.0)]), 60.0)
        # One without a capacity counts as the mean of the others; none at all is a plain mean.
        self.assertAlmostEqual(eh.weighted([(80.0, 10.0), (20.0, None)]), 50.0)
        self.assertAlmostEqual(eh.weighted([(80.0, None), (20.0, None)]), 50.0)
        self.assertIsNone(eh.weighted([(None, 10.0)]))

    def test_the_request_takes_storage(self):
        self.assertEqual(eh.request({'what': 'storage', 'span': 'month', 'back': 1})['view'], 'storage')


class TheSettings(unittest.TestCase):
    def test_every_kind_is_found(self):
        src = eh.sources(PREFS)
        self.assertEqual(src.from_grid, ['sensor.p1_meter_energy'])
        self.assertEqual(src.to_grid, ['sensor.grid_export_energy'])
        self.assertEqual(src.solar, ['sensor.inverter_solar_energy'])
        self.assertEqual(src.from_battery, ['sensor.battery_energy'])
        self.assertEqual(src.to_battery, ['sensor.battery_charged_energy'])
        self.assertEqual(len(src.devices), 8)
        self.assertEqual(src.devices[0].name, 'EV')

    def test_a_grid_of_before_2026_3_with_lists(self):
        prefs = {'energy_sources': [{'type': 'grid', 'flow_from': [{'stat_energy_from': 'sensor.a'}, {'stat_energy_from': 'sensor.b'}],
                                     'flow_to': [{'stat_energy_to': 'sensor.c'}]}]}
        src = eh.sources(prefs)
        self.assertEqual((src.from_grid, src.to_grid), (['sensor.a', 'sensor.b'], ['sensor.c']))

    def test_a_battery_by_direction_sums_to_its_pair(self):
        prefs = {'energy_sources': [{'type': 'battery', 'stat_energy_to_home': 'sensor.h', 'stat_energy_to_grid': 'sensor.g',
                                     'stat_energy_from_grid': 'sensor.fg', 'stat_energy_from_solar': 'sensor.fs'}]}
        src = eh.sources(prefs)
        self.assertEqual((sorted(src.from_battery), sorted(src.to_battery)), (['sensor.g', 'sensor.h'], ['sensor.fg', 'sensor.fs']))

    def test_a_parent_outside_the_settings_is_no_parent(self):
        prefs = {'device_consumption': [{'stat_consumption': 'sensor.a', 'included_in_stat': 'sensor.gone'}]}
        self.assertIsNone(eh.sources(prefs).devices[0].parent)

    def test_the_device_of_a_power_sensor(self):
        self.assertEqual(eh.device_for(PREFS, 'sensor.heat_pump_power'), 'sensor.heat_pump_energy')
        self.assertEqual(eh.device_for(PREFS, 'sensor.heat_pump_energy'), 'sensor.heat_pump_energy')
        self.assertIsNone(eh.device_for(PREFS, 'sensor.nothing'))


def rows(w, values):
    """Recorder rows in milliseconds, as Home Assistant sends them since 2023.9."""
    return [{'start': s * 1000, 'end': (s + 3600) * 1000, 'change': v} for s, v in zip(w.starts, values) if v is not None]


class TheMessage(unittest.TestCase):
    def setUp(self):
        self.w = eh.window('day', 1, at(2026, 12, 6, 10, 8), AMS)
        n = len(self.w.starts)
        grid = [0.3] * n
        solar = [0.0] * 8 + [1.0] * 8 + [0.0] * 8
        export = [0.0] * 8 + [0.4] * 8 + [0.0] * 8
        result = {
            'sensor.p1_meter_energy': rows(self.w, grid),
            'sensor.grid_export_energy': rows(self.w, export),
            'sensor.inverter_solar_energy': rows(self.w, solar),
            'sensor.battery_energy': rows(self.w, [0.0] * n),
            'sensor.battery_charged_energy': rows(self.w, [0.0] * n),
            'sensor.heat_pump_energy': rows(self.w, [0.2] * n),
            'sensor.washing_machine_energy': rows(self.w, [0.0] * 12 + [1.5] + [0.0] * 11),
            'sensor.wallbox_charging_energy': rows(self.w, [0.0] * n),
        }
        self.src = eh.sources(PREFS)
        self.data = eh.changes(result, self.w)

    def test_usage_splits_the_house_as_home_assistant_does(self):
        m = eh.message('usage', self.w, self.src, self.data)
        self.assertEqual(m['k'], ['solar', 'battery', 'grid'])
        self.assertEqual(m['n'], 24)
        self.assertEqual(m['s'][0][9], 0.6)  # solar 1.0, of which 0.4 went to the grid
        self.assertEqual(m['s'][2][9], 0.3)
        self.assertEqual(m['s'][0][2], 0.0)
        self.assertAlmostEqual(m['u'], 24 * 0.3 + 8 * 0.6, places=3)
        self.assertAlmostEqual(sum(m['tot']), m['u'], places=2)

    def test_solar_is_what_was_made_and_where_it_went(self):
        m = eh.message('solar', self.w, self.src, self.data)
        self.assertEqual(m['k'], ['solar', 'return'])
        self.assertAlmostEqual(m['u'], 8.0)
        self.assertEqual(m['tot'], [4.8, 3.2])

    def test_a_device_over_its_period(self):
        m = eh.message('device', self.w, self.src, self.data, device='sensor.washing_machine_energy')
        self.assertEqual(m['tot'], [1.5])
        self.assertEqual(m['s'][0][12], 1.5)
        self.assertEqual(m['k'], ['c2'])  # its place in the Energy settings picks its colour

    def test_an_hour_without_a_row_is_not_zero(self):
        w = self.w
        data = eh.changes({'sensor.p1_meter_energy': rows(w, [0.3] * 12 + [None] * 12)}, w)
        m = eh.message('usage', w, eh.sources({'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.p1_meter_energy'}]}), data)
        self.assertEqual(m['s'][0][11], 0.3)
        self.assertIsNone(m['s'][0][12])

    def test_devices_biggest_first_with_what_none_measures(self):
        m = eh.message('devices', self.w, self.src, self.data, per=2)
        self.assertEqual([r['e'] for r in m['d']], ['sensor.heat_pump_energy', 'sensor.washing_machine_energy'])
        self.assertEqual((m['pg'], m['pages']), (0, 1))
        self.assertAlmostEqual(m['t'], 24 * 0.2 + 1.5)
        self.assertAlmostEqual(m['x'], m['u'] - m['t'], places=2)

    def test_a_device_with_devices_inside_it_opens_them(self):
        prefs = {'energy_sources': [{'type': 'grid', 'stat_energy_from': 'sensor.grid'}],
                 'device_consumption': [{'stat_consumption': 'sensor.kitchen', 'name': 'Kitchen'},
                                        {'stat_consumption': 'sensor.oven', 'included_in_stat': 'sensor.kitchen'},
                                        {'stat_consumption': 'sensor.kettle', 'included_in_stat': 'sensor.kitchen'},
                                        {'stat_consumption': 'sensor.tv'}]}
        w = self.w
        data = eh.changes({'sensor.grid': rows(w, [1.0] * 24), 'sensor.kitchen': rows(w, [0.5] * 24),
                           'sensor.oven': rows(w, [0.3] * 24), 'sensor.kettle': rows(w, [0.1] * 24),
                           'sensor.tv': rows(w, [0.05] * 24)}, w)
        src = eh.sources(prefs)
        top = eh.message('devices', w, src, data)
        self.assertEqual([(r['e'], r.get('in')) for r in top['d']], [('sensor.kitchen', 2), ('sensor.tv', None)])
        self.assertAlmostEqual(top['d'][0]['v'], 12.0)
        self.assertAlmostEqual(top['x'], 24 - 12 - 1.2, places=2)
        inside = eh.message('devices', w, src, data, group='sensor.kitchen')
        self.assertEqual(inside['name'], 'Kitchen')
        self.assertEqual([r['e'] for r in inside['d']], ['sensor.oven', 'sensor.kettle'])
        self.assertAlmostEqual(inside['x'], 12 - 7.2 - 2.4, places=2)
        device = eh.message('device', w, src, data, device='sensor.kitchen')
        self.assertAlmostEqual(device['tot'][0], 24 * 0.1)  # its own: what neither the oven nor the kettle measures

    def test_pages(self):
        prefs = {'device_consumption': [{'stat_consumption': 'sensor.d%d' % i} for i in range(10)]}
        w = self.w
        data = eh.changes({'sensor.d%d' % i: rows(w, [float(i + 1)] + [0.0] * 23) for i in range(10)}, w)
        m = eh.message('devices', w, eh.sources(prefs), data, page=2, per=4)
        self.assertEqual((m['pg'], m['pages']), (2, 3))
        self.assertEqual([r['e'] for r in m['d']], ['sensor.d1', 'sensor.d0'])
        self.assertEqual(m['max'], 10.0)
        past = eh.message('devices', w, eh.sources(prefs), data, page=9, per=4)
        self.assertEqual(past['pg'], 2)


class TheForecast(unittest.TestCase):
    def test_only_from_the_hour_that_holds_now(self):
        w = eh.window('day', 0, at(2026, 12, 6, 10, 8), AMS)
        hours = {at(2026, 12, 6, h).astimezone(timezone.utc).isoformat(): 500 for h in range(8, 16)}
        out = eh.forecast_buckets({'abc': {'wh_hours': hours}}, ['abc'], w)
        self.assertEqual(out[9], 0.0)
        self.assertEqual(out[10], 0.5)
        self.assertEqual(out[15], 0.5)

    def test_none_without_a_forecast(self):
        w = eh.window('day', 0, at(2026, 12, 6, 10), AMS)
        self.assertIsNone(eh.forecast_buckets({}, ['abc'], w))


class TheRequest(unittest.TestCase):
    def test_checked(self):
        self.assertEqual(eh.request({'what': 'usage', 'span': 'day', 'back': '1'})['back'], 1)
        self.assertIsNone(eh.request({'what': 'usage', 'span': 'decade'}))
        self.assertIsNone(eh.request({'what': 'device', 'span': 'day'}))
        self.assertIsNone(eh.request({'what': 'usage', 'span': 'day', 'back': '-1'}))
        self.assertIsNone(eh.request({'what': 'usage', 'span': 'day', 'back': '9999'}))
        self.assertIsNone(eh.request({'what': 'devices', 'span': 'month', 'per': '50'}))


if __name__ == '__main__':
    unittest.main()
