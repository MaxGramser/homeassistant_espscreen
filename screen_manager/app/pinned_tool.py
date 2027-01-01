"""A program of someone else that the app fetches once, when it is first needed, and keeps in its data.

What only some homes need, and what changes far less often than the app does, is not part of the app's image: Node
(node_runtime.py) and the tools a plugin is drawn with (draw_tools.py). Both are fetched by the same rules, which are here.

Pinned as everything a release builds with is (docs/RELEASING.md): one version, one file per kind of machine, and its
SHA-256. A file that is another one is thrown away, never run. Nothing here moves by itself, and a home that cannot fetch it
(no internet, a full disk) keeps working without.

What a tool says of itself is its class: where it lies (`file`), how it comes out of its archive (`unpack`) and how it
shows that it runs here (`try_it`).
"""
import asyncio
import hashlib
import logging
from pathlib import Path
import platform
import shutil
import time

LOG = logging.getLogger('screen_manager')

# After a try that failed, the next question that comes this much later tries again.
PAUSE = 60
PIECE = 1 << 20


class NoRoom(OSError):
    """The disk has no room for it."""


def machine():
    """What this machine's builds are called, or '' for one that Linux builds are not for (a Mac an app is developed on)."""
    return platform.machine() if platform.system() == 'Linux' else ''


class PinnedTool:
    NAME = ''        # what the log calls it
    FROM = ''        # who answers when it is fetched
    PREFIX = ''      # its name on the disk, before its version
    ROOM = 0         # the archive and the tool beside each other for a moment, with some room to spare

    def __init__(self, folder, version, build, address):
        """`build`: (the name of this machine's file, its SHA-256, its size in bytes), or None for a machine without one."""
        self.folder, self.version, self.build, self.address = Path(folder), version, build, address
        self.task, self.got = None, 0
        self.why, self.failed_at, self.error = '', None, None   # why it did not come in, in words, when, and the error

    @property
    def file(self):
        return self.folder / f'{self.PREFIX}{self.version}'

    def percent(self):
        """How much of it has come in; what is left after the download is the unpacking, a few seconds."""
        return min(99, 100 * self.got // self.build[2]) if self.build else 0

    def want(self):
        """Have it fetched unless it is there, on its way, or failed a moment ago. '' while it is on its way, or why not."""
        if self.task is not None and not self.task.done():
            return ''
        if self.build is None:
            return f'there is no {self.NAME} for this machine'
        if self.failed_at is not None and time.monotonic() - self.failed_at < PAUSE:
            return self.why
        self.why, self.failed_at, self.error, self.got = '', None, None, 0
        self.task = asyncio.get_running_loop().create_task(self._fetch())
        return ''

    async def _fetch(self):
        archive = self.folder / 'download.tar.xz'
        try:
            await asyncio.to_thread(self._make_room)
            await self._download(archive)
            await asyncio.to_thread(self.unpack, archive)
            await self.try_it()
            await asyncio.to_thread(self._forget_others)
            LOG.info('Drawing: %s %s is in (%s)', self.NAME, self.version, self.build[0])
        except asyncio.CancelledError:
            raise
        except Exception as error:  # whatever it was, the editor goes on without it and it is tried again later
            self.why, self.failed_at = str(error) or type(error).__name__, time.monotonic()
            self.error = error
            await asyncio.to_thread(self.forget, self.file)
            LOG.warning('Drawing: %s did not come in (%s)', self.NAME, self.why)
        finally:
            archive.unlink(missing_ok=True)

    def _make_room(self):
        self.folder.mkdir(parents=True, exist_ok=True)
        free = shutil.disk_usage(self.folder).free
        if free < self.ROOM:
            raise NoRoom(f'{free >> 20} MB of disk is free, {self.ROOM >> 20} MB is needed')

    async def _download(self, archive):
        import aiohttp
        _, digest, size = self.build
        seen = hashlib.sha256()
        limit = aiohttp.ClientTimeout(total=None, sock_connect=15, sock_read=30)
        async with aiohttp.ClientSession(timeout=limit) as http, http.get(self.address) as response:
            if response.status != 200:
                raise OSError(f'{self.FROM} answered {response.status}')
            with open(archive, 'wb') as kept:
                async for piece in response.content.iter_chunked(PIECE):
                    self.got += len(piece)
                    if self.got > size:
                        raise ValueError('it is larger than it should be')
                    seen.update(piece)
                    await asyncio.to_thread(kept.write, piece)
        if seen.hexdigest() != digest:
            raise ValueError('it is not the file this app was made with')

    def unpack(self, archive):
        """Out of its archive to `file`, made whole or not at all (blocking: off the loop)."""
        raise NotImplementedError

    async def try_it(self):
        """It runs here: a machine without a library it needs, or a disk that runs nothing, says so now."""
        raise NotImplementedError

    async def says(self, *command, env=None):
        """(exit code, what it said) of a first try."""
        process = await asyncio.create_subprocess_exec(*command, stdout=asyncio.subprocess.PIPE,
                                                       stderr=asyncio.subprocess.STDOUT, env=env or {})
        said = (await asyncio.wait_for(process.communicate(), 30))[0].decode('utf-8', 'replace').strip()
        return process.returncode, said

    @staticmethod
    def forget(path):
        if path.is_dir():
            shutil.rmtree(path, ignore_errors=True)
        else:
            path.unlink(missing_ok=True)

    def _forget_others(self):
        """The version of the app before this one."""
        for other in self.folder.glob(f'{self.PREFIX}*'):
            if other != self.file:
                self.forget(other)

    async def close(self):
        if self.task is not None and not self.task.done():
            self.task.cancel()
            await asyncio.gather(self.task, return_exceptions=True)
