"""The store's pictures (plugins/shots.py) and why a plugin suits a home (plugins/at_home.py)."""
import hashlib
import sys
import tempfile
import types
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager' / 'app'), str(ROOT / 'tests')]

import plugin_manifest as pm  # noqa: E402
import aiohttp  # noqa: E402
from plugins import at_home, shelf, shots  # noqa: E402
from test_plugins import manifest  # noqa: E402

BODY = b'RIFF\x00\x00\x00\x00WEBPVP8 picture'


def picture(file='cover.webp', body=BODY, **more):
    return {'file': file, 'width': 960, 'height': 540, 'bytes': len(body), 'sha256': hashlib.sha256(body).hexdigest(), **more}


class Response:
    def __init__(self, body, status=200):
        self.body, self.status, self.headers = body, status, {'Content-Length': str(len(body))}
        self.content_length = len(body)
        self.content = types.SimpleNamespace(iter_chunked=self.chunks)

    async def chunks(self, _size):
        yield self.body

    async def __aenter__(self):
        return self

    async def __aexit__(self, *_):
        return False


class Shop(shots.Shots, shelf.Shelf):
    """The trait alone: one plugin of the index, and a web that counts what is asked of it."""

    def __init__(self, folder, answer=BODY):
        self.data, self.asked, self.answer, self.status = Path(folder), [], answer, 200
        self.entry = types.SimpleNamespace(id='clock', version='1.0.0', source='index')
        self.shots = {'files': {}, 'etag': None, 'checked': 0.0}
        self.fetcher = types.SimpleNamespace(user_agent='test')
        self.http = types.SimpleNamespace(closed=False, get=self.get)
        self.pictures_rest = 0.0

    def listed(self):
        return {'clock': self.entry}

    def get(self, url):
        self.asked.append(url)
        if isinstance(self.answer, Exception):
            raise self.answer
        return Response(self.answer, self.status)


class TheList(unittest.TestCase):
    def read(self, **about):
        return shots.read_list({'format': 1, 'plugins': {'clock': {'1.0.0': about}}})

    def test_a_picture_is_taken_only_whole(self):
        good = self.read(cover=picture(), shots=[picture('1.webp', kind='saver', theme='dark')])[('clock', '1.0.0')]
        self.assertEqual((good['cover']['file'], good['shots'][0]['kind'], good['shots'][0]['theme']), ('cover.webp', 'saver', 'dark'))
        for wrong in (picture('../index.json'), picture('10.webp'), {**picture(), 'sha256': 'x'}, {**picture(), 'bytes': 10 ** 9},
                      {**picture(), 'width': 99999}, {**picture(), 'height': True}, 'cover.webp', None):
            self.assertEqual(self.read(cover=wrong, shots=[wrong]), {}, wrong)

    def test_what_the_bench_could_not_show_has_none(self):
        self.assertEqual(self.read(none='hardware of a screen', tried='2027-01-02'), {})
        for data in (None, [], {'format': 2, 'plugins': {}}, {'format': 1, 'plugins': []}, {'format': 1, 'plugins': {'clock': 3}}):
            self.assertEqual(shots.read_list(data), {})


class ThePictures(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.shop = Shop(folder.name)
        self.shop.shots['files'] = shots.read_list({'format': 1, 'plugins': {'clock': {'1.0.0': {
            'cover': picture(), 'shots': [picture('1.webp', kind='tiles', theme='light')]}}}})

    async def test_fetched_once_and_kept(self):
        self.assertEqual(await self.shop.shot('clock', 'cover.webp'), BODY)
        self.assertEqual(await self.shop.shot('clock', 'cover.webp'), BODY)
        self.assertEqual(self.shop.asked, [shots.SHOTS_URL.format(name='clock-1.0.0/cover.webp')])

    async def test_other_bytes_than_the_list_names_are_refused(self):
        self.shop.answer = BODY + b'!'
        self.assertIsNone(await self.shop.shot('clock', 'cover.webp'))

    async def test_without_internet_one_question_is_enough(self):
        self.shop.answer = aiohttp.ClientConnectionError('no route')
        self.assertIsNone(await self.shop.shot('clock', 'cover.webp'))
        self.assertIsNone(await self.shop.shot('clock', '1.webp'))
        self.assertEqual(len(self.shop.asked), 1)
        self.shop.answer, self.shop.pictures_rest = BODY, 0.0
        self.assertEqual(await self.shop.shot('clock', '1.webp'), BODY)

    async def test_one_picture_that_is_gone_holds_up_no_other(self):
        self.shop.status = 404
        self.assertIsNone(await self.shop.shot('clock', 'cover.webp'))
        self.shop.status = 200
        self.assertEqual(await self.shop.shot('clock', '1.webp'), BODY)

    async def test_only_what_is_listed_is_asked_for(self):
        for plugin, file in (('clock', '2.webp'), ('clock', '../index.json'), ('other', 'cover.webp')):
            self.assertIsNone(await self.shop.shot(plugin, file))
        self.assertEqual(self.shop.asked, [])

    async def test_someones_own_code_has_no_pictures_of_the_index(self):
        self.assertTrue(self.shop.shots_of(self.shop.entry)['cover']['url'].startswith('api/plugins/clock/shots/cover.webp?v='))
        self.shop.entry.source = 'folder'
        self.assertEqual(self.shop.shots_of(self.shop.entry), {'cover': None, 'shots': []})
        self.assertIsNone(await self.shop.shot('clock', 'cover.webp'))


class AtHome(unittest.TestCase):
    def home(self, states=None, registry=(), devices=(), services=(), country=None):
        return at_home.Home(types.SimpleNamespace(states={k: {'attributes': v} for k, v in (states or {}).items()},
                                                  registry=list(registry), devices=list(devices), services=dict.fromkeys(services, {}), country=country))

    def plugin(self, tiles=(), actions=(), commands=(), network=()):
        return {'tiles': [{'domains': [], 'options': [], **tile} for tile in tiles],
                'permissions': {'home_assistant_actions': list(actions), 'ha_commands': list(commands), 'network': list(network)}}

    def test_a_real_manifest_reads(self):
        self.assertIsNone(at_home.reason(pm.check(manifest()), self.home()))

    def test_an_integration_that_is_here(self):
        plugin = self.plugin(actions=['music_assistant.play_media'])
        self.assertEqual(at_home.reason(plugin, self.home(services=['music_assistant', 'light'])), {'kind': 'integration', 'name': 'Music Assistant'})
        self.assertIsNone(at_home.reason(plugin, self.home(services=['light'])))
        home = self.home(services=['webostv'])
        home.integrations = {'webostv': 'LG webOS TV'}
        self.assertEqual(at_home.reason(self.plugin(actions=['webostv.button']), home), {'kind': 'integration', 'name': 'LG webOS TV'})

    def test_one_device_that_fills_a_tile(self):
        options = [{'id': 'nozzle', 'kind': 'entity', 'domains': ['sensor'], 'matches': ['nozzle']},
                   {'id': 'bed', 'kind': 'entity', 'domains': ['sensor'], 'matches': ['bed']}]
        states = {'sensor.p1_nozzle': {}, 'sensor.p1_bed': {}, 'sensor.garden_bed': {}}
        registry = [{'entity_id': 'sensor.p1_nozzle', 'device_id': 'a'}, {'entity_id': 'sensor.p1_bed', 'device_id': 'a'},
                    {'entity_id': 'sensor.garden_bed', 'device_id': 'b'}]
        devices = [{'id': 'a', 'name': 'P1S'}, {'id': 'b', 'name': 'Garden'}]
        plugin = self.plugin(tiles=[{'options': options}])
        self.assertEqual(at_home.reason(plugin, self.home(states, registry, devices)), {'kind': 'device', 'name': 'P1S'})
        self.assertIsNone(at_home.reason(plugin, self.home(states, registry[1:], devices)))

    def test_an_entity_with_what_the_tile_reads(self):
        plugin = self.plugin(tiles=[{'domains': ['sensor'], 'has_attributes': ['prices_today']}])
        self.assertEqual(at_home.reason(plugin, self.home({'sensor.power': {'prices_today': [], 'friendly_name': 'Power price'}})),
                         {'kind': 'entity', 'name': 'Power price'})
        self.assertIsNone(at_home.reason(plugin, self.home({'sensor.power': {}})))

    def test_a_service_of_this_country(self):
        plugin = self.plugin(network=['feeds.nos.nl'])
        self.assertEqual(at_home.reason(plugin, self.home(country='NL')), {'kind': 'country', 'name': 'NL'})
        self.assertIsNone(at_home.reason(plugin, self.home(country='DE')))
        self.assertIsNone(at_home.reason(self.plugin(network=['api.example.io']), self.home(country='IO')))

    def test_one_kind_of_thing(self):
        plugin = self.plugin(commands=['call_service:calendar.get_events'])
        self.assertEqual(at_home.reason(plugin, self.home({'calendar.waste': {}})), {'kind': 'domain', 'name': 'calendar'})
        self.assertIsNone(at_home.reason(plugin, self.home({'light.hall': {}})))
        self.assertIsNone(at_home.reason(self.plugin(actions=['light.toggle']), self.home({'light.hall': {}})))


if __name__ == '__main__':
    unittest.main()
