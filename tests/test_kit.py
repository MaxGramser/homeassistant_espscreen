"""One kit of parts (components/smart_display/kit.h): a page or a card takes its boxes, words, keys, rows of choices and
sliders from it and says how they are with props, as a page of components does. A part made by hand beside it is a part
that misses the next change: the press, the rim on paper, the touch a finger needs.

The counts below are what was left when the kit came; they only go down. A new part goes in the kit, or takes one there.
"""
import re
import unittest

from tests.firmware_sources import ROOT as COMPONENT

KIT = {'kit.h', 'kit.cpp'}
# What makes a part without the kit, and in how many places of the component that is still done.
LEFT = {
    'lv_obj_create(': 9,
    'lv_label_create(': 28,
}


def sources():
    return {path.name: re.sub(r'//[^\n]*', '', path.read_text())
            for path in sorted(COMPONENT.iterdir()) if path.suffix in ('.h', '.cpp') and path.name not in KIT}


class Kit(unittest.TestCase):
    def test_a_slider_is_the_kits(self):
        for name, text in sources().items():
            self.assertNotIn('lv_slider_create(', text, f'{name} makes a slider of its own: kit::slider')

    def test_a_row_of_choices_is_the_kits(self):
        for name, text in sources().items():
            self.assertNotIn('lv_buttonmatrix_create(', text, f'{name} makes a row of choices of its own: kit::segments')

    def test_a_card_has_no_numbers_for_what_its_keys_do(self):
        # A key names the function it calls (card_keys_lvgl.h): a number beside a switch elsewhere has to be looked up.
        for name, text in sources().items():
            self.assertNotRegex(text, r'\bdetail_command\b|\bCMD_[A-Z]', f'{name}: a key of a card answers with a function (card_key)')

    def test_every_key_answers_a_finger_the_same_way(self):
        # A key is darker and a little smaller under a finger, and the kit alone says how much (kit::gives). A cover of
        # the media library is a picture, no key, and an alarm's shield grows by itself.
        for name, text in sources().items():
            if name not in ('media_library.cpp', 'alarm_panel_lvgl.h'):
                self.assertNotIn('transform_width(', text, f'{name}: a key that gives under a finger calls kit::gives')
        kit = (COMPONENT / 'kit.cpp').read_text()
        self.assertIn('if (!props.row) gives(k);', kit)
        self.assertIn('if (screen_motion::still()) return;', kit)

    def test_a_slow_finger_taps_too(self):
        # LVGL sends no short click after a press of 400 ms, so what listens for it alone is dead under a slow finger. The
        # kit says what a tap is (kit::taps, kit::repeats, kit::taps_and_holds); web/wasm/test_keys_held.mjs proves it.
        for name, text in sources().items():
            self.assertNotRegex(text, r'add_event_cb\([^;]*LV_EVENT_SHORT_CLICKED\b[^;]*\);', f'{name}: a tap is kit::taps')

    def test_parts_made_by_hand_only_go_down(self):
        texts = sources()
        for call, most in LEFT.items():
            places = {name: text.count(call) for name, text in texts.items() if call in text}
            count = sum(places.values())
            self.assertLessEqual(count, most, f'{call} outside the kit, in {places}: take kit::box, kit::words, kit::icon or kit::key')
            self.assertEqual(count, most, f'{call} is down to {count}: write that number in LEFT')


if __name__ == '__main__':
    unittest.main()
