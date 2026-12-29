"""Made-up robot vacuums as Home Assistant shows them, (registry entries, states): `plain` stands on a charger, `docked`
has a dock that washes, empties and doses, a device of its own that asks for everything at once. Used by the render stage
`notices` (run.py)."""
FEATURES = 4 | 8 | 16 | 32 | 512 | 4096 | 8192 | 16384


def _home(state, rows):
    entries = [{'entity_id': 'vacuum.robot', 'translation_key': None, 'device_id': 'robot'}]
    states = {'vacuum.robot': {'state': state, 'attributes': {'friendly_name': 'Robot', 'supported_features': FEATURES, 'fan_speed': 'max',
                                                              'fan_speed_list': ['quiet', 'balanced', 'turbo', 'max']}}}
    for entity, key, value, attrs in rows:
        entries.append({'entity_id': entity, 'translation_key': key, 'device_id': 'dock' if '.dock_' in entity else 'robot'})
        states[entity] = {'state': value, 'attributes': attrs}
    return entries, states


PROBLEM, SECONDS = {'device_class': 'problem'}, {'device_class': 'duration', 'unit_of_measurement': 's'}


def plain(state='docked', error='none', water='on', late=True):
    return _home(state, [('binary_sensor.robot_water', 'water_shortage', water, PROBLEM), ('sensor.robot_error', 'vacuum_error', error, {}),
                         ('sensor.robot_main_brush', 'main_brush_time_left', '109673', SECONDS),
                         ('sensor.robot_filter', 'filter_time_left', '-430327' if late else '430327', SECONDS),
                         ('sensor.robot_sensor', 'sensor_time_left', '-110660' if late else '110660', SECONDS)])


def docked(state='docked', error='none', clean=True):
    """`clean` False: there is water, and the dirty tank is what it asks for first."""
    water, dock = ('on', 'water_empty') if clean else ('off', 'ok')
    return _home(state, [('sensor.robot_error', 'vacuum_error', error, {}), ('binary_sensor.robot_water', 'water_shortage', water, PROBLEM),
                         ('sensor.robot_filter', 'filter_time_left', '-430327', SECONDS), ('button.robot_reset_filter', 'reset_air_filter_consumable', 'unknown', {}),
                         ('sensor.dock_error', 'dock_error', dock, {}), ('binary_sensor.dock_clean', 'clean_box_empty', water, PROBLEM),
                         ('binary_sensor.dock_dirty', 'dirty_box_full', 'on', PROBLEM), ('binary_sensor.dock_bin', 'bin_full', 'on', {}),
                         ('sensor.dock_strainer', 'strainer_time_left', '-7200', SECONDS), ('button.dock_empty', 'empty_dustbin', 'unknown', {}),
                         ('button.dock_reset_strainer', 'reset_dock_strainer_consumable', 'unknown', {})])
