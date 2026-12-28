"""Node, with which the app draws the editor's tiles itself (face_drawer.py, docs/EMULATOR_ARCHITECTURE.md "Who draws" and
"Drawn ahead").

The editor's tiles are drawn by the screens' own firmware, which every browser runs by itself. For the few that cannot, and
ahead while nobody is there, the app runs that same firmware, and for that it needs Node: 128 MB. A home that draws nothing
ahead and has a browser that can needs none of it, and it changes far less often than the app does. So it is not part of the
app's image. It is fetched once, the first time there is something to draw, and kept in the app's data.

Pinned as everything a release builds with is (docs/RELEASING.md): one version, one file per kind of machine, and the
SHA-256 nodejs.org publishes for it. A file that is another one is thrown away, never run. Nothing here moves by itself,
and a home that cannot fetch it (no internet, a full disk) keeps working: the editor then shows its tiles by their names.

What it does not know: what Node is asked to run. `path()` is a program, or None while there is none.
"""
import asyncio
import hashlib
import logging
import os
from pathlib import Path
import platform
import shutil
import tarfile
import time

import atomic

LOG = logging.getLogger('screen_manager')

VERSION = '24.24.0'
# What platform.machine() says, the build of it, its SHA-256 (SHASUMS256.txt of that version) and its size in bytes.
BUILDS = {
    'aarch64': ('linux-arm64', '1d72b6c0f94bed300f455af7a57c373b1b899cf6768c51176b336a200db5de31', 31173808),
    'x86_64': ('linux-x64', 'e18f625c59096773a08eabc889e41a9b44a265478ca3ad36441b66f8216dde17', 32331820),
}
URL = 'https://nodejs.org/dist/v{version}/node-v{version}-{build}.tar.xz'
FOLDER = 'drawer'
# The archive and the program beside each other for a moment, with some room to spare.
ROOM = 300 << 20
# After a try that failed, the next question that comes this much later tries again.
PAUSE = 60
PIECE = 1 << 20


class NodeRuntime:
    def __init__(self, data, machine=None, url=URL):
        self.folder = Path(data) / FOLDER
        self.build = BUILDS.get(machine or (platform.machine() if platform.system() == 'Linux' else ''))
        self.url = url
        self.task, self.got = None, 0
        self.why, self.failed_at = '', None

    @property
    def file(self):
        return self.folder / f'node-{VERSION}'

    def path(self):
        """The program to run, or None. `DRAWER_NODE` names another one (the tests, a bench); a machine nodejs.org's
        Linux builds are not for (a Mac an app is developed on) uses its own."""
        named = os.environ.get('DRAWER_NODE')
        if named:
            return named
        if self.build is None:
            return shutil.which('node')
        return str(self.file) if self.file.is_file() else None

    def percent(self):
        """How much of it has come in; what is left after the download is the unpacking, a few seconds."""
        return min(99, 100 * self.got // self.build[2]) if self.build else 0

    def want(self):
        """Have it fetched unless it is there, on its way, or failed a moment ago. '' while it is on its way, or why not."""
        if self.task is not None and not self.task.done():
            return ''
        if self.build is None:
            return 'there is no Node for this machine'
        if self.failed_at is not None and time.monotonic() - self.failed_at < PAUSE:
            return self.why
        self.why, self.failed_at, self.got = '', None, 0
        self.task = asyncio.get_running_loop().create_task(self._fetch())
        return ''

    async def _fetch(self):
        archive = self.folder / 'download.tar.xz'
        try:
            await asyncio.to_thread(self._make_room)
            await self._download(archive)
            await asyncio.to_thread(self._unpack, archive)
            await self._try()
            await asyncio.to_thread(self._forget_others)
            LOG.info('Drawing: Node %s is in (%s)', VERSION, self.build[0])
        except asyncio.CancelledError:
            raise
        except Exception as error:  # whatever it was, the editor goes on without it and it is tried again later
            self.why, self.failed_at = str(error) or type(error).__name__, time.monotonic()
            self.file.unlink(missing_ok=True)
            LOG.warning('Drawing: Node did not come in (%s)', self.why)
        finally:
            archive.unlink(missing_ok=True)

    def _make_room(self):
        self.folder.mkdir(parents=True, exist_ok=True)
        free = shutil.disk_usage(self.folder).free
        if free < ROOM:
            raise OSError(f'{free >> 20} MB of disk is free, {ROOM >> 20} MB is needed')

    async def _download(self, archive):
        import aiohttp
        name, digest, size = self.build
        seen = hashlib.sha256()
        limit = aiohttp.ClientTimeout(total=None, sock_connect=15, sock_read=30)
        async with aiohttp.ClientSession(timeout=limit) as http, \
                http.get(self.url.format(version=VERSION, build=name)) as response:
            if response.status != 200:
                raise OSError(f'nodejs.org answered {response.status}')
            with open(archive, 'wb') as kept:
                async for piece in response.content.iter_chunked(PIECE):
                    self.got += len(piece)
                    if self.got > size:
                        raise ValueError('it is larger than it should be')
                    seen.update(piece)
                    await asyncio.to_thread(kept.write, piece)
        if seen.hexdigest() != digest:
            raise ValueError('it is not the file this app was made with')

    def _unpack(self, archive):
        """The one file of it that is needed, made whole or not at all."""
        with tarfile.open(archive, 'r:xz') as held:
            wanted = f'node-v{VERSION}-{self.build[0]}/bin/node'
            for member in held:
                if member.name == wanted and member.isfile():
                    source = held.extractfile(member)
                    atomic.write_pieces(self.file, iter(lambda: source.read(PIECE), b''), 0o755)
                    return
        raise ValueError('there is no program in it')

    async def _try(self):
        """It runs here: a machine without a library it needs, or a disk that runs nothing, says so now."""
        process = await asyncio.create_subprocess_exec(str(self.file), '--version', stdout=asyncio.subprocess.PIPE,
                                                       stderr=asyncio.subprocess.STDOUT, env={})
        said = (await asyncio.wait_for(process.communicate(), 30))[0].decode('utf-8', 'replace').strip()
        if process.returncode or said != f'v{VERSION}':
            raise OSError(f'it does not run here: {said[:200]}')

    def _forget_others(self):
        """The version of the app before this one."""
        for other in self.folder.glob('node-*'):
            if other != self.file:
                other.unlink(missing_ok=True)

    async def close(self):
        if self.task is not None and not self.task.done():
            self.task.cancel()
            await asyncio.gather(self.task, return_exceptions=True)
