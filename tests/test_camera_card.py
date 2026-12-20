"""A camera's controls (docs/CAMERA.md, "Controls"; camera_card.py): what the app finds on a camera's device by Home
Assistant's translation keys (a Reolink that holds, an EZVIZ that steps a press), what a tile's `camera` option changes,
and the `cc` block the screen gets."""
from pathlib import Path
import json
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager/app'))
import camera_card

CAM = 'camera.front_door_fluent'


def entry(eid, key):
    return {'entity_id': eid, 'translation_key': key, 'platform': 'reolink'}


def reolink():
    """(states, device) of a Reolink pan-tilt camera as Home Assistant 2026.11 reports one: buttons that move while
    held and a stop, a zoom number, day and night as a select, and its switches."""
    b = 'button.front_door_'
    device = [entry(CAM, 'fluent'), entry(b + 'ptz_up', 'ptz_up'), entry(b + 'ptz_down', 'ptz_down'), entry(b + 'ptz_left', 'ptz_left'),
              entry(b + 'ptz_right', 'ptz_right'), entry(b + 'ptz_stop', 'ptz_stop'), entry(b + 'guard_go_to', 'guard_go_to'),
              entry('number.front_door_zoom', 'zoom'), entry('select.front_door_day_night_mode', 'day_night_mode'),
              entry('switch.front_door_privacy_mode', 'privacy_mode'), entry('switch.front_door_auto_tracking', 'auto_tracking'),
              entry('switch.front_door_infrared_lights_in_night_mode', 'ir_lights'), entry('siren.front_door_siren', 'siren'),
              entry('switch.front_door_record', 'record'), {**entry('light.front_door_floodlight', 'floodlight'), 'disabled_by': 'integration'}]
    states = {e['entity_id']: {'state': 'unknown', 'attributes': {}} for e in device}
    states['number.front_door_zoom'] = {'state': '8', 'attributes': {'min': 0, 'max': 32, 'step': 1, 'friendly_name': 'Front door Zoom'}}
    states['select.front_door_day_night_mode'] = {'state': 'auto', 'attributes': {'options': ['auto', 'color', 'blackwhite'], 'friendly_name': 'Front door Day night mode'}}
    states['switch.front_door_privacy_mode'] = {'state': 'off', 'attributes': {'friendly_name': 'Front door Privacy mode'}}
    states['switch.front_door_auto_tracking'] = {'state': 'on', 'attributes': {'friendly_name': 'Front door Auto tracking'}}
    states['siren.front_door_siren'] = {'state': 'off', 'attributes': {'friendly_name': 'Front door Siren'}}
    return states, device


def ezviz():
    """An EZVIZ that moves a step a press: four buttons, no stop, privacy and sleep as switches (ids without keys)."""
    device = [{'entity_id': 'camera.cam', 'platform': 'ezviz'}] + [
        {'entity_id': f'button.cam_ptz_{d}', 'platform': 'ezviz'} for d in ('up', 'down', 'left', 'right')] + [
        {'entity_id': 'switch.cam_privacy', 'platform': 'ezviz'}, {'entity_id': 'switch.cam_sleep', 'platform': 'ezviz'}]
    states = {e['entity_id']: {'state': 'off', 'attributes': {}} for e in device}
    for e in device:
        if e['entity_id'].startswith('button.'):
            states[e['entity_id']]['state'] = 'unknown'
    return states, device


class Found(unittest.TestCase):
    def test_reolink(self):
        states, device = reolink()
        slots = camera_card.found(CAM, device)
        self.assertEqual(slots['up'], 'button.front_door_ptz_up')
        self.assertEqual(slots['stop'], 'button.front_door_ptz_stop')
        self.assertEqual(slots['zoom'], 'number.front_door_zoom')
        self.assertEqual(slots['ir'], 'switch.front_door_infrared_lights_in_night_mode')
        self.assertNotIn('light', slots)  # disabled in Home Assistant: not offered
        self.assertNotIn('record', slots)  # a setting, not a control

    def test_ezviz_by_id(self):
        _, device = ezviz()
        slots = camera_card.found('camera.cam', device)
        self.assertEqual(slots['left'], 'button.cam_ptz_left')
        self.assertEqual(slots['privacy'], 'switch.cam_privacy')
        self.assertNotIn('stop', slots)


class Payload(unittest.TestCase):
    def test_reolink_block(self):
        states, device = reolink()
        block = camera_card.payload(CAM, states, device, {}, device_name='Front door')
        self.assertEqual(block['mv'], ['button.front_door_ptz_up', 'button.front_door_ptz_down', 'button.front_door_ptz_left', 'button.front_door_ptz_right'])
        self.assertEqual(block['st'], 'button.front_door_ptz_stop')
        self.assertEqual(block['z'], ['number.front_door_zoom', 0, 32, 1, 8])
        self.assertEqual(block['md'][0:2], ['select.front_door_day_night_mode', 0])
        roles = [row[1] for row in block['sw']]
        self.assertEqual(roles, ['privacy', 'tracking', 'ir', 'siren'])
        self.assertEqual(next(r for r in block['sw'] if r[1] == 'siren')[4], 1)  # held
        self.assertEqual(next(r for r in block['sw'] if r[1] == 'tracking')[3], 1)
        self.assertNotIn('pv', block)
        self.assertNotIn('tk', block)  # no keys on the tile unless chosen
        self.assertLess(len(json.dumps(block, separators=(',', ':'))), 1024)

    def test_privacy_on(self):
        states, device = reolink()
        states['switch.front_door_privacy_mode']['state'] = 'on'
        self.assertEqual(camera_card.payload(CAM, states, device)['pv'], 1)

    def test_privacy_keeps_the_panel(self):
        # A Reolink under its privacy mode makes every other part unavailable: they stay, so the rows stay put.
        states, device = reolink()
        before = camera_card.payload(CAM, states, device)
        states['switch.front_door_privacy_mode']['state'] = 'on'
        for eid, state in states.items():
            if eid != 'switch.front_door_privacy_mode' and not eid.startswith('camera.'):
                state['state'] = 'unavailable'
        block = camera_card.payload(CAM, states, device)
        self.assertEqual(block['pv'], 1)
        self.assertEqual((block['mv'], block['st'], block['hm']), (before['mv'], before['st'], before['hm']))
        self.assertEqual([r[1] for r in block['sw']], [r[1] for r in before['sw']])

    def test_unavailable_parts_left_out(self):
        states, device = reolink()
        states['number.front_door_zoom']['state'] = 'unavailable'
        states['button.front_door_ptz_stop']['state'] = 'unavailable'
        block = camera_card.payload(CAM, states, device)
        self.assertNotIn('z', block)
        self.assertNotIn('st', block)

    def test_options(self):
        states, device = reolink()
        block = camera_card.payload(CAM, states, device, {'camera': {'hide': ['move', 'siren'], 'tile': 'move'}})
        self.assertNotIn('mv', block)
        self.assertNotIn('tk', block)  # keys need directions
        self.assertNotIn('siren', [r[1] for r in block['sw']])
        self.assertEqual(camera_card.payload(CAM, states, device, {'camera': {'panel': False}}), None)
        block = camera_card.payload(CAM, states, device, {'camera': {'panel': False, 'tile': 'move_privacy'}})
        self.assertEqual((block['pn'], block['tk']), (0, 2))

    def test_picked_by_hand(self):
        states, device = ezviz()
        states['light.porch'] = {'state': 'on', 'attributes': {'friendly_name': 'Porch'}}
        block = camera_card.payload('camera.cam', states, device, {'camera': {'pick': {'light': 'light.porch', 'sleep': ''}}})
        self.assertEqual([r[1] for r in block['sw']], ['privacy', 'light'])
        self.assertNotIn('st', block)

    def test_nothing_to_control(self):
        self.assertIsNone(camera_card.payload('camera.plain', {'camera.plain': {'state': 'idle'}}, [{'entity_id': 'camera.plain'}]))


class Validate(unittest.TestCase):
    def test_defaults_are_not_stored(self):
        self.assertIsNone(camera_card.validate({'tile': 'none', 'panel': True, 'hide': [], 'pick': {}}))
        self.assertEqual(camera_card.validate({'hide': ['siren', 'move']}), {'hide': ['move', 'siren']})

    def test_refused(self):
        for bad in ({'tile': 'all'}, {'panel': 'no'}, {'hide': ['record']}, {'pick': {'up': 'switch.x'}}, {'pick': {'nope': ''}}, {'more': 1}, []):
            with self.assertRaises(ValueError, msg=bad):
                camera_card.validate(bad)

    def test_the_layout_keeps_it_on_a_camera_only(self):
        import core
        layout = lambda options, entity=CAM: {'title': 'Home', 'tiles': [{'entity': entity, 'slot': 0, 'options': options}]}
        out = core.validate_layout(layout({'camera': {'panel': False, 'hide': ['siren']}}))
        self.assertEqual(out['tiles'][0]['options']['camera'], {'panel': False, 'hide': ['siren']})
        out = core.validate_layout(layout({'camera': {'panel': True}}))
        self.assertNotIn('camera', out['tiles'][0].get('options', {}))
        with self.assertRaises(ValueError):
            core.validate_layout(layout({'camera': {'panel': False}}, 'light.hall'))
        with self.assertRaises(ValueError):
            core.validate_layout(layout({'camera': {'tile': 'everything'}}))

if __name__ == '__main__':
    unittest.main()
