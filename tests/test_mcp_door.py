"""The door of the MCP server (screen_manager/app/mcp_server/door.py): who may come in, what is said to the Supervisor, and
that the key is never anywhere else."""
import asyncio
import ipaddress
import json
import logging
import os
from pathlib import Path
import stat
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
from aiohttp.test_utils import TestClient, TestServer

from mcp_server import door as doors
from mcp_server.door import Door, keep_key, release
from mcp_server.protocol import MOST_BYTES
from mcp_server.tool import Answer, Refused, Tool, text

LOOP = ipaddress.ip_network('127.0.0.0/8')


async def said(word='nothing'):
    return Answer('Said.', {'word': word})


async def broken():
    raise RuntimeError('the secret inside')


async def refused():
    raise Refused('Not like this.')


TOOLS = [Tool('say', 'Say', 'Says a word.', said, {'word': text('A word.')}, reads=True), Tool('break', 'Break', 'Breaks.', broken), Tool('no', 'No', 'No.', refused)]


class Supervisor:
    """A stand-in for the Supervisor behind the app's session: what it was told, and how it answers."""

    def __init__(self, answers=None):
        self.told, self.answers = [], answers or {}

    def request(self, method, url, headers=None, timeout=None, json=None):
        self.told.append((method, url, headers, json))
        path = url.removeprefix('http://supervisor')
        status, answer = self.answers.get(path, (200, {'result': 'ok', 'data': {'hostname': '6f7a-esp-screen-manager', 'uuid': 'abc'}}))

        class Context:
            async def __aenter__(self):
                async def body():
                    return answer
                return SimpleNamespace(status=status, json=body)

            async def __aexit__(self, *_):
                return False
        return Context()


class DoorCase(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)

    def door(self, version='2026.12.1', supervisor=None, **more):
        async def quick(seconds):
            self.waited.append(seconds)
            await asyncio.sleep(0)
        self.waited = []
        return Door(SimpleNamespace(online=True, version=version), supervisor or Supervisor(), lambda: TOOLS, 'Hello.', self.folder, '1.2.3', inside=LOOP, port=0, wait=quick, **more)

    async def client(self, **more):
        self.d = self.door(**more)
        self.d.key = keep_key(self.folder / 'mcp-key.json')
        client = TestClient(TestServer(self.d.application()))
        await client.start_server()
        self.addAsyncCleanup(client.close)
        return client

    def with_key(self, **more):
        return {'Authorization': f'Bearer {self.d.key}', **more}

    async def ask(self, client, method, **params):
        response = await client.post('/mcp', headers=self.with_key(), json={'jsonrpc': '2.0', 'id': 1, 'method': method, 'params': params})
        self.assertEqual(response.status, 200)
        return await response.json()


class WhoMayAsk(DoorCase):
    async def test_only_with_the_key(self):
        client = await self.client()
        body = {'jsonrpc': '2.0', 'id': 1, 'method': 'tools/list'}
        for headers in ({}, {'Authorization': ''}, {'Authorization': 'Bearer '}, {'Authorization': 'Bearer None'}, {'Authorization': self.d.key},
                        {'Authorization': f'Bearer {self.d.key}x'}, {'Authorization': f'Bearer {self.d.key[:-1]}'}, {'Authorization': f'bearer {self.d.key}'},
                        {'Authorization': 'Bearer é'}):
            response = await client.post('/mcp', headers=headers, json=body)
            self.assertEqual((response.status, await response.text()), (401, ''), headers)
        self.assertEqual((await client.post('/mcp', headers=self.with_key(), json=body)).status, 200)

    async def test_nothing_without_a_key_made(self):
        client = await self.client()
        self.d.key = None
        self.assertEqual((await client.post('/mcp', headers={'Authorization': 'Bearer None'}, json={})).status, 401)

    async def test_a_broken_request_leaves_no_key_in_the_log(self):
        """aiohttp logs the line of a request it cannot read, and that can be the one with the key."""
        door = self.door()
        self.assertTrue(await door.open('127.0.0.1'))
        self.addAsyncCleanup(door.close)
        with self.assertLogs(level='DEBUG') as logs:
            logging.getLogger('screen_manager').info('so there is a line')
            for broken in (f'POST /mcp HTTP/1.1\r\nHost: x\r\nAuthorization\x01: Bearer {door.key}\r\n\r\n', f'Bearer {door.key}\r\n\r\n'):
                reader, writer = await asyncio.open_connection(*door.runner.addresses[0][:2])
                writer.write(broken.encode())
                self.assertIn(b' 400 ', (await reader.read(200))[:40])
                writer.close()
        self.assertNotIn(door.key, '\n'.join(logs.output))

    async def test_only_from_the_supervisors_network(self):
        client = await self.client()
        self.d.inside = doors.INSIDE
        self.assertEqual((await client.post('/mcp', headers=self.with_key(), json={})).status, 403)
        # Home Assistant on the machine's own network comes in from the gateway of that network, the apps from beside it.
        for address, may in (('172.30.32.1', True), ('172.30.33.7', True), ('172.30.34.1', False), ('192.168.1.10', False), ('127.0.0.1', False), ('', False), ('::1', False)):
            refusal = self.d.allowed(SimpleNamespace(remote=address, headers=self.with_key()))
            self.assertEqual(refusal is None, may, address)

    async def test_no_browser(self):
        client = await self.client()
        for origin in ('http://homeassistant.local:8123', 'null', 'https://evil.example'):
            self.assertEqual((await client.post('/mcp', headers=self.with_key(Origin=origin), json={})).status, 403)

    async def test_other_ways_in_are_closed(self):
        client = await self.client()
        for method in ('get', 'delete', 'put', 'options'):
            self.assertEqual((await getattr(client, method)('/mcp')).status, 401)
            self.assertEqual((await getattr(client, method)('/mcp', headers=self.with_key())).status, 405)
        for path in ('/', '/api/screens', '/mcp/', '/mcp/x', '/../data/mcp-key.json'):
            self.assertEqual((await client.post(path, headers=self.with_key(), json={})).status, 404, path)

    async def test_a_message_too_large(self):
        client = await self.client()
        self.assertEqual((await client.post('/mcp', headers=self.with_key(), data=b'"' + b'a' * MOST_BYTES + b'"')).status, 413)

        async def pieces():
            for _ in range(20):
                yield b'a' * 65536
        # Without a length told beforehand it is counted while it comes in.
        self.assertEqual((await client.post('/mcp', headers=self.with_key(), data=pieces())).status, 413)


class Messages(DoorCase):
    async def test_the_handshake(self):
        client = await self.client()
        for asked, given in (('2025-06-18', '2025-06-18'), ('2024-11-05', '2024-11-05'), ('2099-01-01', '2025-11-25'), (None, '2025-11-25'), ([], '2025-11-25')):
            result = (await self.ask(client, 'initialize', protocolVersion=asked))['result']
            self.assertEqual(result['protocolVersion'], given)
        self.assertEqual(result['serverInfo'], {'name': 'Tessera', 'title': 'Tessera', 'version': '1.2.3'})
        self.assertIn('tools', result['capabilities'])
        self.assertEqual((await self.ask(client, 'ping'))['result'], {})

    async def test_a_notification_has_no_answer(self):
        client = await self.client()
        response = await client.post('/mcp', headers=self.with_key(), json={'jsonrpc': '2.0', 'method': 'notifications/initialized'})
        self.assertEqual((response.status, await response.text()), (202, ''))

    async def test_what_is_no_message(self):
        client = await self.client()
        for body in (b'', b'{', b'[]', b'1', b'null', b'"x"', b'{"id":1}', b'\xff\xfe', b'[' * 100000, b'{"jsonrpc":"2.0","id":1,"method":"ping","params":{"a":NaN}}',
                     b'{"jsonrpc":"2.0","id":1,"method":"ping","params":{"a":"\\ud800"}}'):
            response = await client.post('/mcp', headers=self.with_key(), data=body)
            self.assertEqual(response.status, 400, body[:40])
            self.assertIn('error', await response.json())

    async def test_faults_of_the_protocol(self):
        client = await self.client()
        self.assertEqual((await self.ask(client, 'resources/list'))['error']['code'], -32601)
        self.assertEqual((await self.ask(client, 'tools/call', name='nothing'))['error']['code'], -32602)
        self.assertEqual((await self.ask(client, 'tools/call', name=['say']))['error']['code'], -32602)
        for number in (True, None, {}, [1]):
            response = await client.post('/mcp', headers=self.with_key(), json={'jsonrpc': '2.0', 'id': number, 'method': 'ping'})
            self.assertEqual((await response.json())['error']['code'], -32600)

    async def test_a_tool(self):
        client = await self.client()
        self.assertEqual([tool['name'] for tool in (await self.ask(client, 'tools/list'))['result']['tools']], ['say', 'break', 'no'])
        self.assertEqual((await self.ask(client, 'tools/call', name='say', arguments={'word': 'hi'}))['result'],
                         {'content': [{'type': 'text', 'text': 'Said.'}], 'structuredContent': {'word': 'hi'}, 'isError': False})
        result = (await self.ask(client, 'tools/call', name='no'))['result']
        self.assertEqual((result['isError'], result['content'][0]['text']), (True, 'Not like this.'))
        for arguments in ({'wort': 'hi'}, [1], 'x', {'word': {}}):
            self.assertTrue((await self.ask(client, 'tools/call', name='say', arguments=arguments))['result']['isError'], arguments)

    async def test_a_mistake_of_the_app_shows_nothing_of_its_insides(self):
        client = await self.client()
        with self.assertLogs('screen_manager', logging.WARNING):
            result = (await self.ask(client, 'tools/call', name='break'))['result']
        self.assertTrue(result['isError'])
        self.assertNotIn('secret', json.dumps(result))


class TheKey(DoorCase):
    def test_made_once_and_only_for_the_app(self):
        path = self.folder / 'mcp-key.json'
        key = keep_key(path)
        self.assertGreaterEqual(len(key), 40)
        self.assertEqual(keep_key(path), key)
        self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o600)

    def test_a_broken_file_gives_a_new_one(self):
        path = self.folder / 'mcp-key.json'
        for broken in ('', '{', '{"version":1}', '{"version":1,"key":""}', '{"version":1,"key":5}', '{"version":1,"key":"short"}'):
            path.write_text(broken)
            self.assertGreaterEqual(len(keep_key(path)), 40)


class Announcing(DoorCase):
    async def go(self, door, token='s3cret-token'):
        with mock.patch.dict(os.environ, {'SUPERVISOR_TOKEN': token}), self.assertLogs('screen_manager', logging.INFO) as logs:
            logging.getLogger('screen_manager').info('start')
            await door.run()
        self.addAsyncCleanup(door.close)
        self.log = '\n'.join(logs.output)
        self.assertNotIn(token or 'no token', self.log)
        if door.key:
            self.assertNotIn(door.key, self.log)

    def test_versions(self):
        for version, found in (('2026.12.0', (2026, 12)), ('2026.12.0b3', (2026, 12)), ('2027.1.0.dev202612290220', (2027, 1)), ('2026.9', (2026, 9)), ('', None), (None, None), ('dev', None)):
            self.assertEqual(release(version), found)

    async def test_home_assistant_hears_of_it(self):
        supervisor = Supervisor()
        door = self.door(supervisor=supervisor)
        await self.go(door)
        method, url, headers, body = supervisor.told[-1]
        self.assertEqual((method, url, headers), ('POST', 'http://supervisor/discovery', {'Authorization': 'Bearer s3cret-token'}))
        self.assertEqual(body, {'service': 'mcp', 'config': {'url': 'http://6f7a-esp-screen-manager:0/mcp', 'token': door.key}})
        self.assertIsNotNone(door.runner)

    async def test_an_older_home_assistant_is_told_nothing(self):
        for version in ('2026.11.3', '2025.12.0', 'odd'):
            supervisor, seen = Supervisor(), []
            door = self.door(version, supervisor)

            async def an_hour(seconds):
                seen.append((list(supervisor.told), door.runner))
                if len(seen) == 60:
                    door.ha.version = '2026.12.0'   # updated, while the app went on running
                await asyncio.sleep(0)
            door.wait = an_hour
            await self.go(door)
            self.assertEqual((len(seen), [one for one in seen if one != ([], None)]), (60, []))
            self.assertEqual(self.log.count('MCP server: off'), 1)   # one line in all that time, and no warning
            self.assertNotIn('WARNING', self.log)
            self.assertIsNotNone(door.runner)
            self.assertEqual(len(supervisor.told), 2)

    async def test_without_a_supervisor_there_is_no_port(self):
        door = self.door()
        await self.go(door, token='')
        self.assertIsNone(door.runner)

    async def test_it_waits_for_home_assistant(self):
        door = self.door()
        door.ha.online = False

        async def wait(seconds):
            door.ha.online = True
        door.wait = wait
        await self.go(door)
        self.assertIsNotNone(door.runner)

    async def test_a_supervisor_that_refuses(self):
        for answers in ({'/discovery': (400, {'result': 'error', 'message': 's3cret-token'})}, {'/discovery': (403, {})}, {'/addons/self/info': (200, {'result': 'ok', 'data': {}})},
                        {'/addons/self/info': (200, {'result': 'ok', 'data': {'hostname': 'evil.example/x'}})}, {'/addons/self/info': (200, [])}):
            door = self.door(supervisor=Supervisor(answers))
            await self.go(door)
            self.assertEqual(self.waited, list(doors.AGAIN))
            self.assertIsNone(door.runner)

    async def test_whatever_breaks_stays_here(self):
        door = self.door()
        (self.folder / 'file').write_text('')
        door.folder = self.folder / 'file'   # no folder, so the key can be kept nowhere
        await self.go(door)
        self.assertIsNone(door.runner)
        door = self.door()
        door.announce = mock.AsyncMock(side_effect=RuntimeError)
        await self.go(door)
        self.assertIsNone(door.runner)

    def test_the_app_says_so_to_the_supervisor(self):
        config = (Path(__file__).resolve().parents[1] / 'screen_manager' / 'config.yaml').read_text()
        self.assertRegex(config, r'(?m)^discovery:\n  - mcp$')
        self.assertNotIn(str(doors.PORT), config)   # no port of the machine leads to it


if __name__ == '__main__':
    unittest.main()
