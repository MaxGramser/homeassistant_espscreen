"""The app draws the editor's tiles, for a browser that cannot (docs/EMULATOR_ARCHITECTURE.md, "Who draws").

A browser draws the editor's pages and tiles itself, with the screens' own firmware in WebAssembly, and nearly every one
can. This is for the rest, and for someone who asks for it on a slow tablet: the same firmware, the same files of the
editor's build, run here under Node (drawer/draw.mjs), and the pages sent as pictures with their cards beside them. The
editor shows them as it shows its own (web/src/components/AppPreview.vue), so nothing but the place of the drawing differs.

    drawer = FaceDrawer(node, STATIC)
    answer = await drawer.draw(Question(...))

What it knows: one process, started at the first question and ended a minute after the last, so a home whose browsers draw
runs nothing; one question at a time; the two steps of a picture (the firmware asks, it is fetched, the firmware gets it),
which need its page to stay on the glass. What it does not know: layouts, entities and plugins. What the firmware is told,
and who answers what it asks, comes with the question (routes/preview.py).

The process gets no environment, reads no file but the editor's build, starts nothing and runs no text as script (LOCKS): it
runs plugins' code, as the browser does, behind the same check (plugin_module.py).

What proves it: tests/test_face_drawer.py, and web/wasm/test_app_draws.mjs, which holds its pictures to the browser's to the
pixel.
"""
import asyncio
import contextlib
from dataclasses import dataclass, field
import json
import logging
import os
from pathlib import Path
import re
import time
from typing import Awaitable, Callable

import build_memory

LOG = logging.getLogger('screen_manager')

SCRIPT = Path(__file__).parent / 'drawer' / 'draw.mjs'
# Nobody asked for this long: it ends, and its memory with it (some 150 to 200 MB).
IDLE = 60
# A question that takes longer is not answered: a Raspberry Pi 4 draws nine pages in a fifth of a second.
LONGEST = 45
# Less memory than this and the app does not begin: Home Assistant is worth more than a picture.
ROOM_MB = 400
# How long one page's pictures are waited for, and all of a question's; and the answers that come in within this long go to the
# firmware together.
PAGE_PATIENCE, PATIENCE, TOGETHER = 4, 9, 0.5
# The most one answer may be: thirty-one pages of the largest glass.
MOST = 1 << 26
# It reads what it is told to and no more, starts nothing, and makes no script out of a text, as the page's own rules say in a
# browser (the Content-Security-Policy of server.py).
LOCKS = '--permission', '--disallow-code-generation-from-strings'


class Unable(Exception):
    """Why nothing is drawn, in a few words for the log and the editor's console."""


@dataclass
class Question:
    """One layout to draw. `said`: what draw.mjs is told (glass, language, settings, bundle, plugins, offset). `have`: per
    page what its picture looked like the last time, 0 for none. `only`: one page alone. `patient`: the cards' own
    pictures are fetched before the answer. `cut`: no pages, but every card as a picture of its own. `reply`: a question of the firmware's to its answer, or None; `picture`: an
    address to its bytes, or b''."""
    said: dict
    have: list
    only: int = -1
    patient: bool = False
    cut: bool = False
    reply: Callable[[dict], Awaitable[dict | None]] | None = None
    picture: Callable[[str], Awaitable[bytes]] | None = None
    modules: dict = field(default_factory=dict)  # the plugins' code by its key, for a process that has not had it


def glass_of(given):
    """The glass a browser asks for, as draw.mjs takes it; ValueError for one no screen has."""
    if not isinstance(given, dict):
        raise ValueError('A preview glass is required.')
    bounds = {'width': (160, 2560), 'height': (160, 2560), 'dpi': (60, 400), 'columns': (1, 8), 'rows': (1, 8), 'inks': (0, 16)}
    glass = {}
    for name, (least, most) in bounds.items():
        value = given.get(name)
        if type(value) is not int or not least <= value <= most:
            raise ValueError('Invalid preview glass.')
        glass[name] = value
    profile = given.get('profile')
    if not isinstance(profile, str) or not re.fullmatch(r'[a-z0-9_]{1,40}', profile):
        raise ValueError('Invalid preview glass.')
    form = given.get('form', 'rectangle')
    if form not in ('rectangle', 'round'):
        raise ValueError('Invalid preview glass.')
    return {**glass, 'profile': profile, 'pictures': given.get('pictures') is True, 'dark': given.get('dark') is True,
            **({'form': form} if 'form' in given else {})}


class FaceDrawer:
    def __init__(self, node, static, script=SCRIPT, idle=IDLE, free=build_memory.available_mb):
        self.node, self.static, self.script, self.idle, self.free = node, Path(static), Path(script), idle, free
        self.process, self.reading, self.resting = None, None, None
        self.lock, self.line, self.count = asyncio.Lock(), 0, 0
        self.told = set()  # the plugins' code this process has
        self.owed = [], []  # the answers the firmware is still to get, packets and pictures, and what is still being fetched
        self.fetching = set()

    # ---- The process ----
    async def _start(self):
        node = self.node.path()
        if node is None:
            raise Unable('there is no Node')
        free = self.free()
        if free is not None and free < ROOM_MB:
            raise Unable(f'{free} MB of memory is free, {ROOM_MB} MB is needed')
        self.told.clear()
        self.owed = [], []
        try:
            self.process = await asyncio.create_subprocess_exec(
                node, *LOCKS, f'--allow-fs-read={self.static}/*', f'--allow-fs-read={self.script.parent}/*', str(self.script), str(self.static),
                stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.PIPE, limit=MOST, env={}, cwd='/')
        except OSError as error:
            raise Unable(f'Node does not start: {error}') from error
        # Home Assistant and the screens go before it.
        with contextlib.suppress(OSError):
            os.setpriority(os.PRIO_PROCESS, self.process.pid, 10)
        self.reading = asyncio.get_running_loop().create_task(self._listen(self.process.stderr))

    @staticmethod
    async def _listen(stream):
        """What it says beside its answers, in the app's log for whoever looks."""
        with contextlib.suppress(ValueError):  # a line past any use
            while line := await stream.readline():
                LOG.debug('Drawing: %s', line.decode('utf-8', 'replace').rstrip()[:300])

    async def _ask(self, said):
        if self.process is None or self.process.returncode is not None:
            await self._start()
        self.count += 1
        number, process = self.count, self.process
        try:
            process.stdin.write(json.dumps({**said, 'id': number}).encode() + b'\n')
            await process.stdin.drain()
            # An answer to a question whose asker went away may still be in the line.
            while True:
                line = await asyncio.wait_for(process.stdout.readline(), LONGEST)
                if not line:
                    raise Unable('it ended')
                answer = json.loads(line)
                if answer.get('id') == number:
                    break
        except (OSError, ValueError, asyncio.TimeoutError) as error:
            self.stop()
            raise Unable(f'no answer: {type(error).__name__}') from error
        except Unable:
            self.stop()
            raise
        if answer.get('error'):
            raise Unable(answer['error'])
        return answer

    def _rest(self):
        self.resting = asyncio.get_running_loop().call_later(self.idle, self.stop) if self.process else None

    def stop(self):
        process, self.process = self.process, None
        self.owed = [], []
        if self.resting:
            self.resting.cancel()
            self.resting = None
        if process is not None and process.returncode is None:
            with contextlib.suppress(ProcessLookupError):
                process.kill()

    async def close(self):
        process = self.process
        self.stop()
        if process is not None:
            await process.wait()
        for task in self.fetching:
            task.cancel()
        await asyncio.gather(*self.fetching, *([self.reading] if self.reading else []), return_exceptions=True)

    # ---- A question ----
    async def draw(self, question):
        """The pages of a layout: {'pages': [{at, looks, glass, cards, png?}], 'waits': whether a card still waits for a
        picture of its own}. A page whose picture is the one in `have` comes without it."""
        self.line += 1
        try:
            await self.lock.acquire()
        finally:
            self.line -= 1
        try:
            if self.resting:
                self.resting.cancel()
            return await self._draw(question)
        finally:
            self._rest()
            self.lock.release()

    async def _draw(self, question):
        plugins = question.said.get('plugins') or []

        def said(**more):
            code = [{**plugin, **({} if plugin['key'] in self.told else {'module': question.modules.get(plugin['key'], '')})} for plugin in plugins]
            return {**question.said, 'plugins': code, 'have': question.have, 'only': question.only, 'cut': question.cut, **more}
        if self.process is None or self.process.returncode is not None:
            self.told.clear()
        answer = await self._ask(said(**self._hand_over(standing=False)))
        self.told.update(plugin['key'] for plugin in plugins)
        pages = answer['pages']
        waits = lambda page: any(card.get('wait') for card in page['cards'])  # noqa: E731
        if question.patient:
            until = time.monotonic() + PATIENCE
            for at, page in enumerate(pages):
                if waits(page) and not self.line and time.monotonic() < until:
                    pages[at] = await self._stand(question, said, page, min(until, time.monotonic() + PAGE_PATIENCE))
        return {'pages': pages, 'waits': any(waits(page) for page in pages)}

    async def _stand(self, question, said, page, until):
        """The page stays on the glass while what its cards ask for is fetched: the firmware drops a picture of a page that
        is turned. Until every card has its own, or the time is up, or somebody else has a question."""
        while True:
            have = list(question.have)
            have[page['at']] = page['looks']
            answer = await self._ask(said(have=have, only=page['at'], stay=True, **self._hand_over(standing=True)))
            found = answer['pages'][0]
            page = {**found, **({'png': page['png']} if 'png' not in found and 'png' in page else {})}
            self._fetch(question, answer)
            if not any(card.get('wait') for card in page['cards']) or self.line or time.monotonic() >= until:
                return page
            if self.fetching:
                await asyncio.wait(self.fetching, timeout=min(TOGETHER, max(0, until - time.monotonic())))
            elif not any(self.owed):
                await asyncio.sleep(0.1)

    def _fetch(self, question, answer):
        """What the firmware asked is fetched beside the drawing, so one slow answer holds up nobody. Every answer gets to it,
        with the next question there is when this one ends first: what it got none to it asks again only after ten seconds
        (camera_view.h ASK_AGAIN_MS), and a plugin after as long as it likes."""
        # Awaited first and then put down: what is owed by then is another list than when it was asked.
        async def reply(asked):
            packet = await self._reply(question, asked)  # None as well: then nothing waits for it any more
            self.owed[0].append({'to': asked['to'], 'packet': packet})

        async def picture(image):
            found = await self._picture(question, image)
            self.owed[1].append({'to': image['to'], **found})
        for work in (*map(reply, answer['asks']), *map(picture, answer['images'])):
            task = asyncio.get_running_loop().create_task(work)
            self.fetching.add(task)
            task.add_done_callback(self.fetching.discard)

    def _hand_over(self, standing):
        """The answers that came in: a plugin's with any question, a picture's only while its page stands."""
        packets, pixels = self.owed
        later = [] if standing else [one for one in packets if one['packet'] and one['packet'].get('op') != 'plugin']
        self.owed = later, [] if standing else pixels
        return {'packets': [one for one in packets if one not in later], 'pixels': pixels if standing else []}

    async def _reply(self, question, asked):
        try:
            return await asyncio.wait_for(question.reply(asked), LONGEST) if question.reply else None
        except Exception as error:  # what is not answered is asked again by the firmware itself
            LOG.debug('Drawing: no answer to %s (%s)', asked.get('service'), error)
            return None

    async def _picture(self, question, image):
        import base64
        try:
            body = await question.picture(image['url']) if question.picture else b''
        except Exception as error:
            LOG.debug('Drawing: no picture (%s)', error)
            body = b''
        return {'id': image['id'], 'bytes': base64.b64encode(body).decode()}
