"""One way to show a finger's change before Home Assistant confirms it (docs/OPTIMISTIC.md).

The wish in optimistic.h is that way: these checks keep the doc's field table equal to the code and keep the tile's old
private hold for on and off from coming back. The wish's behaviour is proven in tests/test_optimistic.cpp (a tap goes out
at once, a burst folds into one, a level stands through its fade, ten seconds without a word put it back), and a card painted in
place against the same card built anew in web/wasm/test_card_parts.mjs.
"""
from firmware_sources import runtime_source
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OPTIMISTIC = (ROOT / 'components/smart_display/optimistic.h').read_text()
TILES = runtime_source()
MODEL = (ROOT / 'components/smart_display/runtime_model.h').read_text()
DOC = (ROOT / 'docs/OPTIMISTIC.md').read_text()


def function(source, head):
    """The body of the function that starts with `head`, up to its closing brace at the start of a line."""
    body = source[source.index(head):]
    return body[:body.index('\n}\n')]


def fields():
    body = OPTIMISTIC[OPTIMISTIC.index('enum class Field'):]
    body = body[:body.index('};')]
    return re.findall(r'^\s+([A-Z_]+),', body, re.M)


class OneWish(unittest.TestCase):
    def test_every_field_is_in_the_doc(self):
        names = fields()
        self.assertGreater(len(names), 5)
        table = re.findall(r'^\| `([A-Z_]+)` \|', DOC, re.M)
        self.assertEqual(sorted(names), sorted(table), 'docs/OPTIMISTIC.md: the field table differs from optimistic::Field')

    def test_every_field_is_read_and_written(self):
        # Rule: a field the wish knows is one the tile can show and take back (docs/OPTIMISTIC.md, "Adding a field").
        read, write = function(TILES, 'inline std::string wish_read('), function(TILES, 'inline void wish_write(')
        for name in fields():
            self.assertIn(f'F::{name}', read, f'wish_read does not read {name} (docs/OPTIMISTIC.md, "Adding a field")')
            self.assertIn(f'F::{name}', write, f'wish_write does not write {name} (docs/OPTIMISTIC.md, "Adding a field")')

    def test_no_private_hold_for_on_and_off(self):
        # The tile's own optimistic toggle (firmware 0.2.59 to 0.47.0) is the wish's ON_OFF now.
        for old in ('optimistic_tap', 'undo_optimistic', 'tap_held', 'optimistic_on', 'press_key('):
            self.assertNotIn(old, TILES + MODEL, f'{old}: use wish() (docs/OPTIMISTIC.md)')

    def test_the_console_wishes(self):
        # Rule: a tap on a player's ring is its card's play key, never a bare action the glass does not show (until
        # 0.4.138 it sent media_play_pause and stood still). One that is off is asked without a wish, for its state
        # after that only the player knows (docs/OPTIMISTIC.md, "On the console").
        spot = (ROOT / 'components/smart_display/spot_view.cpp').read_text()
        self.assertIn('rt::media_play(', function(spot, '\nbool tap('))
        self.assertEqual(re.findall(r'rt::action\(.*', spot),
                         ['rt::action("media_player.media_play_pause", rt::media_entity(t));'])

    def test_no_quiet_tap(self):
        # Rule: a choice goes out at once and taps on its way fold into one (tests/test_optimistic.cpp); no quiet time
        # before a tap goes out comes back.
        self.assertNotIn('QUIET_TAP', OPTIMISTIC + TILES, 'a tap waits for nothing: docs/OPTIMISTIC.md')


class CardParts(unittest.TestCase):
    """docs/CARD_PARTS.md: a card that paints itself binds its parts and names its shape."""

    def test_every_card_names_its_shape(self):
        # A card that names no shape is built again on every change of its tile (docs/CARD_PARTS.md).
        shapes = {'render_climate_detail': 'climate_card_shape', 'render_media_detail': 'media_card_shape',
                  'render_light_detail': 'light_card_shape', 'render_cover_detail': 'cover_card_shape',
                  'render_select_detail': 'select_card_shape', 'render_remote_detail': 'select_card_shape', 'render_vacuum_detail': 'vacuum_card_shape',
                  'render_lock_detail': 'security_card_shape', 'render_alarm_detail': 'security_card_shape',
                  'render_weather_detail': 'picture_card_shape', 'render_history_detail': 'picture_card_shape',
                  'render_run_detail': 'entity_shape', 'render_timer_detail': 'entity_shape', 'render_sun_detail': 'entity_shape'}
        # A remote's activities are the select card's rows, drawn by one function for both; an alarm's card and a lock's
        # begin the same way.
        drawn = {'render_select_detail': 'render_options', 'render_alarm_detail': 'security_forget', 'render_lock_detail': 'security_forget'}
        for card in ('render_alarm_detail', 'render_lock_detail'):
            self.assertIn('security_forget(t);', function(TILES, f'inline void {card}('))
        for card in re.findall(r'^inline void (render_[a-z]+_detail)\(', TILES, re.M):
            self.assertIn(card, shapes, f'{card} is a card without a shape (docs/CARD_PARTS.md)')
        # A card built in a unit of its own for the Xtensa literal range (docs/RELEASING.md) is read there.
        units = {'render_weather_detail': ROOT / 'components/smart_display/weather_view.cpp',
                 'render_climate_detail': ROOT / 'components/smart_display/climate_view.cpp',
                 'render_vacuum_detail': ROOT / 'components/smart_display/vacuum_view.cpp'}
        for card, shape in shapes.items():
            body = function(units[card].read_text(), f'\nvoid {card}(') if card in units else function(TILES, f'inline void {drawn.get(card, card)}(')
            self.assertIn(f'card_shaped(t,{shape});', body.replace(' ', '').replace('page.t,', 't,'), f'{card} names no shape (docs/CARD_PARTS.md)')

    def test_every_module_card_names_its_shape(self):
        # The cards of the modules (a calendar's and a to-do list's full screen, a text's field, the robot's card) are
        # built in their own files, which the register of cards names: each names its shape there as well.
        shapes = {('calendar_view', 'open'): 'rt::card_shaped(t, rt::entity_shape);',
                  ('clock_view', 'open'): 'rt::card_shaped(t, page_shape);',
                  ('todo_view', 'open'): 'rt::card_shaped(t, rt::entity_shape);',
                  ('text_edit_view', 'open'): 'rt::card_shaped(t, shape);',
                  ('energy_history_view', 'open'): 'rt::card_shaped(rt::detail_sensor, rt::entity_shape);',
                  ('vacuum_card', 'render'): 'card_shaped(t, card_shape);'}
        kinds = (ROOT / 'components/smart_display/card_kinds_lvgl.h').read_text()
        # A flag of the same name is read or set there, not handed over (vacuum_notices::open, whether the list is up).
        handed = set(re.findall(r'(?<!!)\b(\w+)::(open|render)\b(?! = )', kinds))
        self.assertEqual(sorted(handed), sorted(shapes), 'the register has another card: name its shape here '
                                                         '(docs/CARD_PARTS.md, "Which cards paint themselves")')
        component = ROOT / 'components/smart_display'
        for (space, name), shape in shapes.items():
            home = [path for path in sorted(component.glob('*.cpp')) if f'namespace {space} {{' in path.read_text()]
            self.assertEqual(len(home), 1, f'{space}: one source file builds this card')
            body = function(home[0].read_text(), f'\nvoid {name}(')
            self.assertIn(shape, body, f'{home[0].name} {space}::{name} names no shape (docs/CARD_PARTS.md)')
        # The robot's card names it on each of its ways out: one of its views, or the card itself.
        vacuum = function((component / 'module_vacuum_card.cpp').read_text(), '\nvoid render(')
        self.assertEqual(vacuum.count('card_shaped(t, card_shape);'), vacuum.count('return;') + 1)

    def test_the_pages_over_a_card_wish(self):
        # The lamp page and the effects page change a lamp or a row as a wish and keep no hold of their own.
        for page in ('group_page.h', 'effects_page.h'):
            source = (ROOT / 'components/smart_display' / page).read_text()
            self.assertIn('wish(', source, f'{page} changes a lamp or a row as a wish')
            self.assertNotIn('SENT_HOLD_MS', source, f'{page} keeps no hold of its own')
        # Rule: bound in C++ since app 0.4.86 (runtime_tiles::bind_pages), which the core and the browser preview both call.
        self.assertIn('group_page::wish = wish_part;', TILES, 'the lamp page wishes through the runtime')
        self.assertIn('effects_page::wish = wish_part;', TILES, 'and so does the effects page')
        self.assertIn('runtime_tiles::bind_pages();', (ROOT / 'packages/core.yaml').read_text(), 'core.yaml binds the pages at boot')


if __name__ == '__main__':
    unittest.main()
