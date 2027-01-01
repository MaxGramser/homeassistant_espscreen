"""Node, with which the app draws the editor's tiles itself (face_drawer.py, docs/EMULATOR_ARCHITECTURE.md "Who draws" and
"Drawn ahead").

The editor's tiles are drawn by the screens' own firmware, which every browser runs by itself. For the few that cannot, and
ahead while nobody is there, the app runs that same firmware, and for that it needs Node: 128 MB. A home that draws nothing
ahead and has a browser that can needs none of it, and it changes far less often than the app does. So it is not part of the
app's image. It is fetched once, the first time there is something to draw, and kept in the app's data.

How it is fetched, checked and kept is pinned_tool.py's. A home that cannot fetch it keeps working: the editor then shows
its tiles by their names.

What it does not know: what Node is asked to run. `path()` is a program, or None while there is none.
"""
import os
from pathlib import Path
import shutil
import tarfile

import atomic
import pinned_tool
from pinned_tool import PIECE, PinnedTool

VERSION = '24.24.0'
# What platform.machine() says, the build of it, its SHA-256 (SHASUMS256.txt of that version) and its size in bytes.
BUILDS = {
    'aarch64': ('linux-arm64', '1d72b6c0f94bed300f455af7a57c373b1b899cf6768c51176b336a200db5de31', 31173808),
    'x86_64': ('linux-x64', 'e18f625c59096773a08eabc889e41a9b44a265478ca3ad36441b66f8216dde17', 32331820),
}
URL = 'https://nodejs.org/dist/v{version}/node-v{version}-{build}.tar.xz'
FOLDER = 'drawer'


class NodeRuntime(PinnedTool):
    NAME, FROM, PREFIX, ROOM = 'Node', 'nodejs.org', 'node-', 300 << 20

    def __init__(self, data, machine=None, url=URL):
        build = BUILDS.get(machine or pinned_tool.machine())
        super().__init__(Path(data) / FOLDER, VERSION, build, url.format(version=VERSION, build=build[0]) if build else '')

    def path(self):
        """The program to run, or None. `DRAWER_NODE` names another one (the tests, a bench); a machine nodejs.org's
        Linux builds are not for (a Mac an app is developed on) uses its own."""
        named = os.environ.get('DRAWER_NODE')
        if named:
            return named
        if self.build is None:
            return shutil.which('node')
        return str(self.file) if self.file.is_file() else None

    def unpack(self, archive):
        """The one file of it that is needed."""
        with tarfile.open(archive, 'r:xz') as held:
            wanted = f'node-v{VERSION}-{self.build[0]}/bin/node'
            for member in held:
                if member.name == wanted and member.isfile():
                    source = held.extractfile(member)
                    atomic.write_pieces(self.file, iter(lambda: source.read(PIECE), b''), 0o755)
                    return
        raise ValueError('there is no program in it')

    async def try_it(self):
        code, said = await self.says(str(self.file), '--version')
        if code or said != f'v{VERSION}':
            raise OSError(f'it does not run here: {said[:200]}')
