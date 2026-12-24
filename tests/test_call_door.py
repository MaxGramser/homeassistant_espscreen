"""A doorbell's ring in the middle of a call (docs/CALLS.md): the app holds the call while a screen in it shows the ring,
and brings it back as that view goes, whichever way it goes. `Calls.door` had its test since calls came, and nothing called
it: a ring took the picture of a call away for good (a Guition 4.3, 2026-12-13)."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import calls  # noqa: E402
try:
    from manager import Manager
    from test_alert_broadcast import fake_ha
    HAS_AIOHTTP = True
except ImportError:
    HAS_AIOHTTP = False


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class Door(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.m = Manager(fake_ha(), Path(tmp.name) / 'screens.json')
        self.said = []

        async def call_send(outs):
            self.said += [(out.node, out.state) for out in outs]

        async def sent(screens, message):
            return len(screens)
        self.m.call_send, self.m.doorbell_send = call_send, sent
        self.m.transport = lambda inbox, screen=None: 'esphome.x_screen_message'
        self.m.calls = calls.Calls(new_key=lambda: 'k1')
        self.m.calls.dial('kitchen-screen', 'hall', True, 0)
        self.m.calls.answer('k1', 'hall', 1)

    def ring(self, screen='text.d2_tiles', node='hall'):
        return self.m.doorbells.start('camera.door', 'Front door', 60, [screen], [], None, [node], None, None, 0)

    def heard(self):
        said, self.said = self.said, []
        return said

    async def test_held_while_the_ring_shows(self):
        key = self.ring()
        await self.m.call_door(['hall'], True)
        self.assertEqual(self.heard(), [('kitchen-screen', calls.HELD), ('hall', calls.HELD)])
        # A finger answers the ring: its view stays, and so does the hold.
        await self.m.doorbell_report({'action': 'answered', 'key': key, 'screen': 'hall'})
        self.assertEqual(self.heard(), [])
        # Closed on the screen: the call is there again, at both ends.
        await self.m.doorbell_report({'action': 'closed', 'key': key, 'screen': 'hall'})
        self.assertEqual(self.heard(), [('kitchen-screen', calls.LIVE), ('hall', calls.LIVE)])

    async def test_a_ring_the_app_closes_brings_it_back_too(self):
        key = self.ring()
        await self.m.call_door(['hall'], True)
        self.heard()
        await self.m.doorbell_close(key, ['text.d2_tiles'], [])
        self.assertEqual(self.heard(), [('kitchen-screen', calls.LIVE), ('hall', calls.LIVE)])

    async def test_a_second_ring_keeps_it_held(self):
        first = self.ring()
        await self.m.call_door(['hall'], True)
        second = self.ring()
        await self.m.call_door(['hall'], True)
        self.heard()
        await self.m.doorbell_report({'action': 'missed', 'key': first, 'screen': 'hall'})
        self.assertEqual(self.heard(), [], 'the second ring still shows')
        await self.m.doorbell_report({'action': 'missed', 'key': second, 'screen': 'hall'})
        self.assertEqual(self.heard(), [('kitchen-screen', calls.LIVE), ('hall', calls.LIVE)])

    async def test_a_screen_without_a_call_hears_nothing(self):
        key = self.ring('text.d3_tiles', 'attic')
        await self.m.call_door(['attic'], True)
        await self.m.doorbell_report({'action': 'closed', 'key': key, 'screen': 'attic'})
        self.assertEqual(self.heard(), [])


if __name__ == '__main__':
    unittest.main()
