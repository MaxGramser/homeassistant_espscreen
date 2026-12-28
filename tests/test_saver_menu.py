"""The screensaver on the screen's own settings page (saver_menu.py, module saver_menu, docs/SCREENSAVER.md "On the screen
itself").

- The card offers what the screen can show: a step once it is set up and where the board draws it, the clock always; the
  clock's faces where the screen draws them; a plugin's face or step only on a screen that runs the plugin. A row with
  one option is left out, and the options keep one order whatever is chosen.
- A tap changes the choice the editor changes: Show in standby, the step that goes first (and is on), a step's face.
  Anything this screen was not offered changes nothing.
- The app sends the card to a screen whose hello says saver_menu, in its language, when it changes and once in every
  session, and takes a tap only from that screen's session.
"""
from manager_fixtures import with_screen_grid, seed_layout
import asyncio
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import saver_menu  # noqa: E402
import screen_saver  # noqa: E402
from saver_menu import Screen  # noqa: E402
from core import validate_layout  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from manager import Manager

PLAYER, CAMERA = 'media_player.living_room', 'camera.front_door'
FLIP, DECK, ART = 'plugin:flip_clock.flip', 'plugin:vinyl_deck.deck', 'plugin:gallery.art'
CHOICE = screen_saver.validate({'show': True, 'media': PLAYER, 'camera': CAMERA})
FULL = Screen(pictures=True, photos=True, faces=True)
ENGLISH = json.loads((ROOT / 'screen_manager/translations/en.json').read_text())['addon']['screen']['saver']


def words(key):
    found = ENGLISH
    for part in key.split('.'):
        found = found[part]
    return found


def rows(choice, screen):
    return {row.key: (row.options, row.chosen) for row in saver_menu.offer(choice, screen)}


class Offer(unittest.TestCase):
    def test_a_step_is_offered_once_it_is_set_up_and_drawn(self):
        self.assertEqual(rows(CHOICE, FULL)['first'], (('media', 'camera', 'clock'), 'media'))
        # The photos once the editor chose a folder, on a screen that says it shows them.
        with_photos = screen_saver.validate({**CHOICE, 'photos': {'source': 'media-source://media_source/local/x'}})
        self.assertEqual(rows(with_photos, FULL)['first'][0], ('media', 'photos', 'camera', 'clock'))
        self.assertEqual(rows(with_photos, Screen(pictures=True, faces=True))['first'][0], ('media', 'camera', 'clock'))
        # A board without pictures has the clock alone: nothing to choose first, so no row.
        self.assertNotIn('first', rows(CHOICE, Screen(faces=True)))
        # Nothing set up but the clock: no row either.
        self.assertNotIn('first', rows(screen_saver.validate({'show': True}), FULL))

    def test_the_first_step_is_the_first_that_is_on(self):
        later = screen_saver.validate({**CHOICE, 'order': ['camera', 'clock', 'media', 'photos'], 'off': ['camera']})
        options, chosen = rows(later, FULL)['first']
        # The options keep one order, whatever the order of the steps: a tap never moves the words under the finger.
        self.assertEqual((options, chosen), (('media', 'camera', 'clock'), 'clock'))
        # Every step off: none is chosen.
        dark = screen_saver.validate({**CHOICE, 'off': ['media', 'photos', 'camera', 'clock']})
        self.assertEqual(rows(dark, FULL)['first'][1], '')

    def test_faces_where_the_screen_has_them(self):
        self.assertEqual(rows(CHOICE, FULL)['face'], (('digital', 'glass', 'classic', 'bauhaus'), 'digital'))
        # Without the module's faces and without a plugin's the clock has one face: no row.
        self.assertNotIn('face', rows(CHOICE, Screen(pictures=True)))
        # A plugin's face of the clock, on a screen that runs it, after the core's.
        plugins = Screen(pictures=True, photos=True, faces=True, plugins={FLIP: 'clock', DECK: 'media'})
        chosen = screen_saver.validate({**CHOICE, 'face': FLIP, 'media_face': DECK})
        self.assertEqual(rows(chosen, plugins)['face'], (('digital', 'glass', 'classic', 'bauhaus', FLIP), FLIP))
        # The music's own face and the plugin's, while the music is a step this screen shows.
        self.assertEqual(rows(chosen, plugins)['media_face'], (('', DECK), DECK))
        self.assertNotIn('media_face', rows(screen_saver.validate({**chosen, 'media': ''}), plugins))
        # A face whose plugin left the screen is not offered, and the row shows the screen's own.
        self.assertEqual(rows(chosen, FULL)['face'][1], 'digital')
        self.assertNotIn('media_face', rows(chosen, FULL))

    def test_a_plugins_own_step_once_the_editor_put_it_in_the_order(self):
        screen = Screen(pictures=True, faces=True, plugins={ART: 'own'})
        self.assertEqual(rows(CHOICE, screen)['first'][0], ('media', 'camera', 'clock'))
        added = screen_saver.validate({**CHOICE, 'order': [*CHOICE['order'], ART]})
        self.assertEqual(rows(added, screen)['first'][0], ('media', 'camera', 'clock', ART))
        # On a screen without the plugin it is not offered.
        self.assertEqual(rows(added, FULL)['first'][0], ('media', 'camera', 'clock'))


class Message(unittest.TestCase):
    def test_the_card_in_the_screens_words(self):
        plugins = Screen(pictures=True, faces=True, plugins={DECK: 'media'})
        message = saver_menu.message(CHOICE, plugins, words, {DECK: 'Vinyl deck'})
        self.assertEqual({key: message[key] for key in ('op', 't', 'sw', 's')},
                         {'op': 'saver_menu', 't': 'Screensaver', 'sw': 'Show in standby', 's': 1})
        first, face, media = message['r']
        self.assertEqual(first, {'k': 'first', 'n': 'Shows first', 'c': 0,
                                 'o': [['media', 'Music playing'], ['camera', 'Camera'], ['clock', 'Clock']]})
        self.assertEqual((face['n'], face['o'][3], face['c']), ('Clock face', ['bauhaus', 'Bauhaus'], 0))
        self.assertEqual((media['n'], media['o'], media['c']), ('Music face', [['', 'Standard'], [DECK, 'Vinyl deck']], 0))
        # Show in standby off is 0, and the rows stay: they wait on the screen for the switch.
        self.assertEqual(saver_menu.message({**CHOICE, 'show': False}, plugins, words, {})['s'], 0)

    def test_the_card_fits_what_the_screen_keeps(self):
        many = {f'plugin:p{i}.face': 'clock' for i in range(20)}
        face = rows(CHOICE, Screen(faces=True, plugins=many))['face'][0]
        self.assertEqual(len(face), saver_menu.MAX_OPTIONS)
        # A screen with the clock library keeps more, its faces after Glass, Classic and Bauhaus (docs/CLOCK_FACES.md).
        library = rows(CHOICE, Screen(faces=True, library=True, plugins=many))['face'][0]
        self.assertEqual(len(library), saver_menu.LIBRARY_MAX_OPTIONS)
        self.assertEqual(library[:14], ('digital', 'glass', 'classic', 'bauhaus', *screen_saver.LIBRARY_FACES))
        # The weather behind the clock, only on a screen that draws a sky.
        self.assertNotIn('sky', library)
        self.assertEqual(rows(CHOICE, Screen(faces=True, library=True, skies=True))['face'][0][-1], 'sky')
        # A card of many plugins with long names stays within one message: the last options go that are not chosen,
        # and the chosen one stays wherever it stands.
        # The longest keys a plugin's saver has (72 bytes, screen_saver.PLUGIN_KEY) and names past the screen's 48.
        long = {f'plugin:{"p" * 30}{i:02d}.{"s" * 32}': step
                for i in range(33) for step in ('clock', 'media', 'photos')[i % 3:i % 3 + 1]}
        chosen = sorted(key for key, step in long.items() if step == 'clock')[-1]
        heavy = screen_saver.validate({**CHOICE, 'face': chosen, 'photos': {'source': 'media-source://x'}})
        names = {key: 'x' * 60 for key in long}
        message = saver_menu.message(heavy, Screen(pictures=True, photos=True, faces=True, plugins=long), words, names)
        size = len(json.dumps(message, ensure_ascii=False, separators=(',', ':')).encode())
        self.assertLessEqual(size, saver_menu.MESSAGE_BYTES)
        face = next(row for row in message['r'] if row['k'] == 'face')
        self.assertEqual(face['o'][face['c']][0], chosen)
        self.assertEqual([row['k'] for row in message['r']], ['first', 'face', 'media_face', 'photos_face'])
        self.assertLess(sum(len(row['o']) for row in message['r']), 4 + 12 + 12 + 12, 'options were left out')
        # A name past the screen's 48 bytes is cut as the screen would cut it.
        self.assertEqual({len(words) for row in message['r'] for option, words in row['o'] if option.startswith('plugin:')}, {48})
        # Every word fits the screen's 48 bytes (saver_menu.h, WORDS_BYTES) in every language.
        for path in sorted((ROOT / 'screen_manager/translations').glob('*.json')):
            saver = json.loads(path.read_text())['addon']['screen'].get('saver') or {}
            for value in [v for v in saver.values() if isinstance(v, str)] + \
                         [w for group in ('kinds', 'faces') for w in (saver.get(group) or {}).values()]:
                self.assertLessEqual(len(value.encode()), 48, (path.name, value))


class Apply(unittest.TestCase):
    def test_show_in_standby(self):
        self.assertFalse(saver_menu.apply(CHOICE, FULL, 'show', '0')['show'])
        self.assertTrue(saver_menu.apply({**CHOICE, 'show': False}, FULL, 'show', '1')['show'])
        self.assertIsNone(saver_menu.apply(CHOICE, FULL, 'show', 'yes'))

    def test_a_step_goes_first_and_is_on(self):
        choice = screen_saver.validate({**CHOICE, 'order': ['media', 'photos', 'camera', 'clock'], 'off': ['camera']})
        changed = saver_menu.apply(choice, FULL, 'first', 'camera')
        self.assertEqual((changed['order'], changed['off']), (['camera', 'media', 'photos', 'clock'], []))
        # The rest of the choice is as it was.
        self.assertEqual({k: v for k, v in changed.items() if k not in ('order', 'off')},
                         {k: v for k, v in choice.items() if k not in ('order', 'off')})
        # A step this screen cannot show is not taken: photos without a folder, the music on a board without pictures.
        self.assertIsNone(saver_menu.apply(choice, FULL, 'first', 'photos'))
        self.assertIsNone(saver_menu.apply(choice, Screen(faces=True), 'first', 'media'))

    def test_a_face(self):
        self.assertEqual(saver_menu.apply(CHOICE, FULL, 'face', 'bauhaus')['face'], 'bauhaus')
        flip = Screen(pictures=True, faces=True, plugins={FLIP: 'clock', DECK: 'media'})
        self.assertEqual(saver_menu.apply(CHOICE, flip, 'face', FLIP)['face'], FLIP)
        self.assertEqual(saver_menu.apply(CHOICE, flip, 'media_face', DECK)['media_face'], DECK)
        self.assertEqual(saver_menu.apply({**CHOICE, 'media_face': DECK}, flip, 'media_face', '')['media_face'], '')
        # A face of a plugin the screen does not run, a face of another step, a made-up row: nothing changes.
        for key, value in (('face', FLIP), ('face', 'neon'), ('media_face', FLIP), ('order', 'clock'), ('face', None)):
            self.assertIsNone(saver_menu.apply(CHOICE, FULL if value == FLIP else flip, key, value), (key, value))


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class TheApp(unittest.IsolatedAsyncioTestCase):
    def manager(self, tmp):
        class HA:
            online = True

            def __init__(self):
                self.registry = [{'entity_id': 'text.d1_tiles', 'platform': 'esphome', 'original_name': 'Tile settings', 'device_id': 'd1'},
                                 {'entity_id': 'sensor.d1_node', 'platform': 'esphome', 'original_name': 'Device name', 'device_id': 'd1'},
                                 {'entity_id': 'sensor.d1_fw', 'platform': 'esphome', 'original_name': 'Screen firmware', 'device_id': 'd1'},
                                 {'entity_id': 'select.d1_type', 'platform': 'esphome', 'original_name': 'Guition screen type', 'device_id': 'd1'}]
                self.devices, self.areas = [{'id': 'd1', 'name': 'Hall'}], []
                self.states = {'text.d1_tiles': {'state': 'Synced'}, 'sensor.d1_node': {'state': 'hall'},
                               'sensor.d1_fw': {'state': '0.74.0'}}
                self.changed, self.dirty, self.log = asyncio.Event(), set(), []

            async def send(self, inbox, message, action=None, respond=False):
                self.log.append(('send', inbox, dict(message)))
        m = Manager(with_screen_grid(HA()), Path(tmp) / 'screens.json')
        seed_layout(m, 'text.d1_tiles', validate_layout({'title': 'Hall', 'tiles': [{'entity': 'light.hall', 'name': 'Hall'}]}))
        return m

    async def test_the_card_goes_to_a_screen_that_has_it_and_a_tap_comes_back(self):
        with tempfile.TemporaryDirectory() as tmp:
            m = self.manager(tmp)
            sent = []

            class Sender:
                protocol, session, confirmed = 2, 'S1', 'R1'
                features = {screen_saver.FEATURE, screen_saver.FACES_FEATURE}

                async def auxiliary(self, message, *, session, revision):
                    sent.append((dict(message), session, revision))
                    return True
            m.page_senders['text.d1_tiles'] = sender = Sender()
            notified = []
            m.notify = lambda: notified.append(True)
            screen = m.screen('text.d1_tiles')
            m.savers.set('d1', {'show': True})
            menus = lambda: [s[0] for s in sent if s[0]['op'] == 'saver_menu']
            # A screen without the module (lite, or older firmware) hears no card.
            await m.sync_saver('text.d1_tiles', screen)
            self.assertEqual(menus(), [])
            sender.features = sender.features | {saver_menu.FEATURE}
            await m.sync_saver('text.d1_tiles', screen)
            await m.sync_saver('text.d1_tiles', screen)
            self.assertEqual(len(menus()), 1, 'once per change')
            self.assertEqual([row['k'] for row in menus()[0]['r']], ['face'])
            # A tap from this screen's session on a face it was offered: kept, told to the editor, and the next card says so.
            m.answer_saver_menu({'inbox': 'text.d1_tiles', 'session': 'S1', 'k': 'face', 'v': 'bauhaus'})
            self.assertEqual((m.savers.get('d1')['face'], len(notified)), ('bauhaus', 1))
            await m.sync_saver('text.d1_tiles', screen)
            self.assertEqual(menus()[-1]['r'][0]['c'], 3)
            # A tap from another session, a made-up inbox, an option it was not offered: nothing changes.
            for request in ({'inbox': 'text.d1_tiles', 'session': 'S0', 'k': 'face', 'v': 'glass'},
                            {'inbox': 'text.nobody', 'session': 'S1', 'k': 'face', 'v': 'glass'},
                            {'inbox': 'text.d1_tiles', 'session': 'S1', 'k': 'face', 'v': 'neon'},
                            {'inbox': 'text.d1_tiles', 'session': 'S1', 'k': 'show', 'v': 'off'}, 'face'):
                m.answer_saver_menu(request)
            self.assertEqual((m.savers.get('d1')['face'], len(notified)), ('bauhaus', 1))
            # Show in standby from the screen.
            m.answer_saver_menu({'inbox': 'text.d1_tiles', 'session': 'S1', 'k': 'show', 'v': '0'})
            self.assertFalse(m.savers.get('d1')['show'])
            # A new session hears the card again.
            count = len(menus())
            await m.sync_saver('text.d1_tiles', screen)
            sender.session = 'S2'
            await m.sync_saver('text.d1_tiles', screen)
            self.assertEqual((len(menus()), menus()[-1]['s'], sent[-1][1]), (count + 2, 0, 'S2'))


if __name__ == '__main__':
    unittest.main()
