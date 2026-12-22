"""The Zoom bridge's own page in Home Assistant (bridges/zoom/setup.py, docs/ZOOM.md): codes, the SDK, signing in. Zoom is played."""
import asyncio
import importlib.util
import io
import json
import pathlib
import stat
import sys
import tarfile
import tempfile
import unittest

try:
    from aiohttp import ClientSession, web
except ImportError:
    raise unittest.SkipTest('aiohttp is not installed')

FOLDER = pathlib.Path(__file__).resolve().parents[1] / 'bridges' / 'zoom'


def load(name):
    spec = importlib.util.spec_from_file_location(name, FOLDER / f'{name}.py')
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


bridge = load('bridge')
setup = load('setup')
del sys.modules['setup'], sys.modules['bridge']  # names too plain to leave to other tests
OURS = {'X-Tessera': '1'}
CODES = {'id': 'OI05abcdefghijkl', 'secret': 'sEcReTsEcReTsEcReT'}
# What stands in for run.sh: `build` leaves an engine, else one that answers a sign-in as engine.cpp does.
PLAYED = r'''
import os, pathlib, sys
data = pathlib.Path(sys.argv[1])
if sys.argv[-1] == 'build':
    (data / 'engine' / 'engine').write_text('made')
else:
    why = b'signed in'
    os.write(1, b'E' + len(why).to_bytes(4, 'big') + why)
'''


def sdk(version='7.2.6.6861', chip=setup.CHIP, extra=()):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w:xz') as pack:
        for name in (f'{chip}/libmeetingsdk.so', f'{chip}/h/zoom_sdk.h', 'other/libmeetingsdk.so', *extra):
            item = tarfile.TarInfo(f'zoom-sdk-linux-{version}/{name}')
            item.size = 4
            pack.addfile(item, io.BytesIO(b'zoom'))
    return out.getvalue()


class SetupTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.data = pathlib.Path(self.folder.name)
        self.session = ClientSession()
        played = self.data / 'played.py'
        played.write_text(PLAYED)
        run = [sys.executable, str(played), str(self.data)]
        account = bridge.Account(self.data, self.session)
        self.zoom, self.asked = {}, []

        async def said(method, url, have, **more):
            self.asked.append((url.rsplit('/', 1)[1], more))
            return self.zoom[url.rsplit('/', 1)[1]]
        account.said = said
        self.bridge = bridge.Bridge(account, run)
        self.setup = setup.Setup(self.data, self.bridge, self.session, run)
        self.runner = await self.setup.serve(0, ('127.0.0.1',))
        self.at = 'http://127.0.0.1:%d/' % self.runner.addresses[0][1]
        self.zoom['devicecode'] = (200, {'device_code': 'd', 'user_code': 'ABCD1234', 'interval': 0, 'expires_in': 5,
                                         'verification_uri_complete': 'https://zoom.us/oauth_device?user_code=ABCD1234'})

    async def asyncTearDown(self):
        for job in self.setup.jobs.values():
            job.cancel()
        await self.runner.cleanup()
        await self.session.close()
        self.folder.cleanup()

    async def post(self, path, body=None, headers=OURS):
        async with self.session.post(self.at + path, json=body or {}, headers=headers) as answer:
            return answer.status, await answer.json() if answer.content_type == 'application/json' else None

    async def upload(self, data, part=1000):
        for at in range(0, len(data), part):
            async with self.session.post(f'{self.at}part?at={at}&size={len(data)}', data=data[at:at + part], headers=OURS) as answer:
                if answer.status != 200:
                    return (await answer.json())['why']
        await self.setup.jobs['sdk']
        return self.setup.sdk

    async def test_only_home_assistants_proxy_may_open_it(self):
        runner = await self.setup.serve(0)
        async with self.session.get('http://127.0.0.1:%d/status' % runner.addresses[0][1]) as answer:
            self.assertEqual(answer.status, 403)
        await runner.cleanup()

    async def test_another_site_cannot_change_anything(self):
        self.assertEqual((await self.post('disconnect', headers={}))[0], 403)

    async def test_the_codes_are_kept_private_and_never_shown(self):
        status, said = await self.post('app', CODES)
        self.assertEqual((status, said['app']), (200, True))
        self.assertNotIn(CODES['secret'], json.dumps(said))
        self.assertEqual(stat.S_IMODE((self.data / 'secrets.json').stat().st_mode), 0o600)

    async def test_wrong_codes_are_not_kept(self):
        self.zoom['devicecode'] = (400, {'error': 'invalid_client'})
        self.assertEqual(await self.post('app', CODES), (400, {'why': 'codes_refused'}))
        self.assertEqual(await self.post('app', {'id': 'x', 'secret': ''}), (400, {'why': 'codes_shape'}))
        self.assertFalse((self.data / 'secrets.json').exists())

    async def test_a_link_that_is_not_zooms_is_not_shown(self):
        for link in ('https://zoom.us.example.com/x', 'http://zoom.us/x', 'javascript:alert(1)', 'https://evilzoom.us/'):
            self.assertFalse(setup.zooms_own(link), link)
        self.assertTrue(setup.zooms_own('https://us02web.zoom.us/oauth_device'))

    async def test_signing_in_and_out(self):
        await self.post('app', CODES)
        self.zoom['token'] = (400, {'error': 'authorization_pending'})
        _, said = await self.post('login')
        self.assertEqual(said['login'], {'state': 'waiting', 'code': 'ABCD1234', 'link': 'https://zoom.us/oauth_device?user_code=ABCD1234'})
        await asyncio.sleep(0.05)
        self.zoom['token'] = (200, {'access_token': 'aaa', 'refresh_token': 'rrr', 'expires_in': 3600})
        await asyncio.wait_for(self.setup.jobs['login'], 3)
        said = self.setup.status()
        self.assertEqual(said['login'], {'state': 'done'})
        self.assertNotIn('aaa', json.dumps(said))
        self.assertNotIn('rrr', json.dumps(said))
        self.zoom['revoke'] = (200, {})
        _, said = await self.post('disconnect')
        self.assertEqual((said['login'], said['app']), ({'state': 'none'}, True))
        self.assertEqual(self.asked[-1], ('revoke', {'data': {'token': 'aaa'}}))
        self.assertNotIn('refresh_token', self.bridge.account.have())

    async def test_a_refusal_in_zoom_says_so(self):
        await self.post('app', CODES)
        self.zoom['token'] = (400, {'error': 'access_denied'})
        await self.post('login')
        await asyncio.wait_for(self.setup.jobs['login'], 3)
        self.assertEqual(self.setup.login, {'state': 'error', 'why': 'login_refused'})

    async def test_the_sdk_is_unpacked_for_this_chip_and_built(self):
        self.assertEqual(await self.upload(sdk()), {'state': 'ready', 'version': '7.2.6.6861'})
        self.assertTrue((self.data / 'sdk' / 'h' / 'zoom_sdk.h').is_file())
        self.assertFalse((self.data / 'upload.part').exists())
        again = setup.Setup(self.data, self.bridge, self.session)
        self.assertEqual(again.sdk, {'state': 'ready', 'version': '7.2.6.6861'})

    async def test_an_update_of_the_app_builds_its_engine_again(self):
        await self.upload(sdk())
        engine = self.data / 'engine' / 'engine'
        engine.write_text('of before')
        self.setup.renew()
        self.assertEqual((self.setup.sdk['state'], engine.read_text()), ('ready', 'of before'), 'nothing changed: left alone')
        self.setup.keep(engine='another')
        self.setup.renew()
        self.assertEqual(self.setup.sdk['state'], 'building')
        await self.setup.jobs['sdk']
        self.assertEqual((self.setup.sdk, engine.read_text()), ({'state': 'ready', 'version': '7.2.6.6861'}, 'made'))

    async def test_files_that_are_not_it(self):
        for data, why in ((sdk('7.1.5.4434'), 'sdk_old'), (sdk(chip='mips'), 'sdk_other'), (b'no archive' * 50, 'sdk_broken'),
                          (sdk()[:-60], 'sdk_broken'), (sdk(extra=[f'{setup.CHIP}/../../../out']), 'sdk_broken')):
            with self.subTest(why=why):
                self.assertEqual(await self.upload(data), {'state': 'error', 'why': why})
        self.assertFalse((self.data.parent / 'out').exists())

    async def test_a_part_out_of_order_is_refused(self):
        async with self.session.post(self.at + 'part?at=500&size=1000', data=b'x' * 500, headers=OURS) as answer:
            self.assertEqual((answer.status, await answer.json()), (400, {'why': 'sdk_again'}))

    async def test_it_tries_zoom_without_opening_a_meeting(self):
        await self.post('app', CODES)
        await self.upload(sdk())
        await self.setup.try_out()
        self.assertEqual(self.setup.check, {'state': 'good'})

    async def test_a_bridge_without_an_account_leaves_tessera_s_one_place_free(self):
        come = []

        async def tessera(request):
            come.append(request.headers['X-Tessera-Key'])
            ws = web.WebSocketResponse()
            await ws.prepare(request)
            async for _ in ws:
                pass
            return ws
        app = web.Application()
        app.router.add_get('/zoom/bridge', tessera)
        runner = web.AppRunner(app, shutdown_timeout=0.1)
        await runner.setup()
        await web.TCPSite(runner, '127.0.0.1', 0).start()
        self.zoom.update(revoke=(200, {}), token=(200, {}), meetings=(200, {}))
        running = asyncio.create_task(self.bridge.run(self.session, 'http://127.0.0.1:%d' % runner.addresses[0][1], 'k'))
        try:
            await asyncio.sleep(0.2)
            self.assertEqual(come, [])
            bridge.write_private(self.data / 'secrets.json', {'client_id': 'i', 'client_secret': 's', 'access_token': 'a', 'refresh_token': 'r'})
            for _ in range(100):
                if come:
                    break
                await asyncio.sleep(0.02)
            await asyncio.sleep(0.1)
            self.assertEqual(come, ['k'])
            await self.setup.disconnect({})
            await asyncio.sleep(0.1)
            self.assertTrue(self.bridge.ws is None or self.bridge.ws.closed)
        finally:
            running.cancel()
            await asyncio.gather(running, return_exceptions=True)
            await runner.cleanup()

    async def test_which_meetings_may_show(self):
        _, said = await self.post('only', {'only': ['85264230237']})
        self.assertEqual(said['only'], ['85264230237'])
        self.assertEqual(self.setup.kept()['only'], ['85264230237'])
        self.assertEqual((await self.post('only', {'only': ['../x']}))[0], 400)
        self.assertIsNone((await self.post('only', {'only': None}))[1]['only'])

    async def test_the_key_for_tessera_is_made_once(self):
        path = self.data / 'tessera_zoom_key'
        key = setup.pairing_key(path)
        self.assertGreaterEqual(len(key), 32)
        self.assertEqual(setup.pairing_key(path), key)
        self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o600)

    def test_the_file_for_zoom_asks_for_what_the_bridge_uses_alone(self):
        said = json.loads((FOLDER / 'manifest.json').read_text())
        self.assertEqual([s['scope'] for s in said['oauth_information']['scopes']], ['meeting:read:list_meetings', 'user:read:zak'])


if __name__ == '__main__':
    unittest.main()
