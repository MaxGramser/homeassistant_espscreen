"""The editor left open for hours (tests/endurance): from screen to screen and down the library, again and again, in a real
browser over the app's own server and a made-up home of a thousand entities.

What it holds is what nobody sees in a fresh tab. On 2026-12-14 the library of an editor that was open for a while kept
loading: the editor waited for the whole of the browser's own keeping before it drew, and let go of its canvases without
emptying them, which Safari counts until it draws in none. The version of that morning takes 30 seconds for a jump here
and leaves 2.3 GB of canvases behind in four rounds; since then a jump takes a quarter to half a second and the most that
stands at one time is 80 to 145 MB, round after round.

Chrome runs where there is one (GitHub's runners have it); `CHROME` names another. On a Mac with Apple's tools the same runs in
WebKit, Safari's engine, in a window nobody sees (endurance/webkit.swift). The trial runs on the editor as it was built
(screen_manager/app/static): after a change under web/src, build it first.
"""
import asyncio
import importlib.util
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager/app'), str(ROOT / 'tests')]
HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
CHROMES = ('google-chrome', 'google-chrome-stable', 'chromium', 'chromium-browser', '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome')

# Three stretches of the library and the first one again, which the browser keeps by then.
ROUNDS = 4
MB = 1_000_000
# The most on canvases at one time: what is in sight and near, and the 48 MB kept for a scroll back (stores/faces.ts
# SPARE), each with its copy on the page. On 2026-12-14 145 MB at most on a laptop and 203 MB on a runner of GitHub, which
# is slower at keeping what left; before the canvases were emptied 350 MB after one round and 700 MB after two. Safari on
# a phone stops at 384.
PIXELS = 300 * MB
# What is left once the library is gone: the overview's own pictures. 12 MB on 2026-12-14.
LEFT = 40 * MB
# A jump, in milliseconds: the middle one of a round, and the slowest. A quarter to half a second and 2.1 s on a laptop, 0.6 s
# and 2.7 s on a runner of GitHub.
MIDDLE, SLOWEST = 2500, 12000
# The library's tiles that stand on the page with their card at the end of a round: what is near, and not what was passed
# (web/src/components/LibraryShelf.vue). 64 to 126 of the 1023 on 2026-12-16; before that all 1023 stood there by the third
# round, and the middle jump went from 650 ms in the first round to 1177 ms in the fourth, where it now stays under 500.
CARDS = 400
# The whole trial takes a minute on a laptop.
PATIENCE = 600


def chrome():
    named = os.environ.get('CHROME')
    return named or next((found for found in map(shutil.which, CHROMES) if found), None)


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class LeftOpen(unittest.IsolatedAsyncioTestCase):
    async def trial(self, command):
        """What the page says at the end, opened by `command(address, folder)`."""
        from aiohttp.test_utils import TestServer
        from endurance import home
        said = asyncio.get_running_loop().create_future()
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
            server = TestServer(home.app(folder, lambda told: said.done() or said.set_result(told)))
            await server.start_server()
            browser = None
            try:
                browser = subprocess.Popen(command(f'{server.make_url("/")}?rounds={ROUNDS}', folder), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                return await asyncio.wait_for(said, PATIENCE)
            except asyncio.TimeoutError:
                self.fail(f'the browser said nothing for {PATIENCE} s (it {"still runs" if browser.poll() is None else f"ended with {browser.returncode}"})')
            finally:
                if browser:
                    browser.terminate()
                    try:
                        await asyncio.to_thread(browser.wait, 10)
                    except subprocess.TimeoutExpired:
                        browser.kill()
                        browser.wait()
                await server.close()

    def holds(self, told):
        self.assertIsNone(told.get('failed'), told.get('troubles'))
        self.assertEqual(told['troubles'], [], 'the page threw')
        self.assertEqual((told['screens'], told['kept']), (4, 3200), 'the trial ran on what it says it runs on')
        for number, each in enumerate(told['rounds'], 1):
            where = f'round {number} of {ROUNDS}: {each}'
            self.assertGreater(each['furthest'], 4000, f'the library was scrolled, {where}')
            self.assertLess(each['pixels'], PIXELS, f'canvases were let go of without being emptied (web/src/model/canvas-room.ts), {where}')
            self.assertLess(each['cards'], CARDS, f'the library keeps the cards it passed, {where}')
            self.assertLess(statistics.median(each['waits']), MIDDLE, f'the library keeps loading, {where}')
            self.assertLess(max(each['waits']), SLOWEST, f'a card keeps loading, {where}')
        self.assertLess(told['left'], LEFT, 'canvases of the library that nobody shows any more')
        self.assertGreater(told['shown'], 0, 'the overview shows its screens')

    async def test_in_chrome(self):
        found = chrome()
        if not found:
            # A run without it would be a green one that looked at nothing (as the layout audit without its preview).
            self.assertFalse(os.environ.get('CI'), 'no Chrome on this runner: name one in CHROME')
            self.skipTest('no Chrome here')
        # A runner's own user may not make the sandbox Chrome wants; the page is our own.
        bare = ['--no-sandbox'] if os.environ.get('CI') else []
        self.holds(await self.trial(lambda address, folder: [found, '--headless=new', *bare, f'--user-data-dir={folder}/chrome', '--no-first-run',
                                                            '--disable-background-networking', '--window-size=1440,900', address]))

    @unittest.skipUnless(sys.platform == 'darwin' and shutil.which('swiftc') and not os.environ.get('CI'), "WebKit, Safari's engine, is on a Mac with Apple's tools")
    async def test_in_the_engine_of_safari(self):
        def window(address, folder):
            subprocess.run(['swiftc', '-O', str(ROOT / 'tests/endurance/webkit.swift'), '-o', f'{folder}/webkit'], check=True, capture_output=True)
            return [f'{folder}/webkit', address]
        self.holds(await self.trial(window))


if __name__ == '__main__':
    unittest.main()
