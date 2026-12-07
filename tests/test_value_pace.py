"""A sensor's value goes to the screens at most once every few seconds (screen_manager/app/value_pace.py, GitHub #539).
When this fails, read the head of value_pace.py: what is paced, and why a quiet sensor still goes at once."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))

from value_pace import ValuePace  # noqa: E402


class ValuePaceTest(unittest.TestCase):
    def test_a_quiet_sensor_goes_at_once(self):
        pace = ValuePace(5)
        self.assertEqual(pace.take({'sensor.power'}, 100.0), ({'sensor.power'}, None))

    def test_a_sensor_that_just_went_waits_for_its_beat(self):
        pace = ValuePace(5)
        pace.take({'sensor.power'}, 100.0)
        self.assertEqual(pace.take({'sensor.power'}, 101.0), (set(), 105.0))
        self.assertEqual(pace.take({'sensor.power'}, 103.0), (set(), 105.0))
        # Its beat: it goes, once, with the last value (the sync loop reads the state as it is now).
        self.assertEqual(pace.take(set(), 105.0), ({'sensor.power'}, None))
        self.assertEqual(pace.take({'sensor.power'}, 106.0), (set(), 110.0))

    def test_what_a_finger_controls_is_never_paced(self):
        pace = ValuePace(5)
        for moment in (100.0, 100.3, 100.6):
            self.assertEqual(pace.take({'light.desk', 'switch.fan'}, moment), ({'light.desk', 'switch.fan'}, None))

    def test_waiting_sensors_go_together_in_one_beat(self):
        pace = ValuePace(5)
        pace.take({'sensor.a'}, 100.0)
        pace.take({'sensor.b'}, 102.0)
        # Both changed again: they wait, and the first beat (sensor.a's) takes both at once.
        self.assertEqual(pace.take({'sensor.a', 'sensor.b'}, 103.0), (set(), 105.0))
        self.assertEqual(pace.take(set(), 105.0), ({'sensor.a', 'sensor.b'}, None))
        # From then on they share one beat.
        self.assertEqual(pace.take({'sensor.a', 'sensor.b'}, 106.0), (set(), 110.0))

    def test_a_sensor_of_a_lamps_pass_still_waits(self):
        pace = ValuePace(5)
        pace.take({'sensor.power'}, 100.0)
        self.assertEqual(pace.take({'sensor.power', 'light.desk'}, 101.0), ({'light.desk'}, 105.0))

    def test_everything_drawn_again_takes_what_waits(self):
        pace = ValuePace(5)
        pace.take({'sensor.power'}, 100.0)
        pace.take({'sensor.power'}, 101.0)
        self.assertEqual(pace.take(None, 102.0), (None, None))
        self.assertEqual(pace.take(set(), 106.0), (set(), None))

    def test_a_chatty_sensor_goes_once_a_beat(self):
        pace = ValuePace(5)
        sent = 0
        for tick in range(600):  # a minute of reports every 0.1 s, a pass every 0.25 s at most
            out, _ = pace.take({'sensor.power'}, 100.0 + tick * 0.1)
            sent += len(out)
        self.assertLessEqual(sent, 13)


if __name__ == '__main__':
    unittest.main()
