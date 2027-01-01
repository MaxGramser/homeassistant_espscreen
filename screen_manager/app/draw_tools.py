"""The tools a plugin is drawn with on this machine (plugins/drawing.py, docs/EMULATOR_ARCHITECTURE.md, "Drawing a plugin on
this machine"): the pinned Emscripten and the headers a plugin's code is compiled against, packed by tools/draw_tools.py and
published by .github/workflows/draw-tools.yml.

Most homes never need them, so they are fetched at the first drawing (pinned_tool.py) and kept in /data/draw_tools, which
Settings' clean-up takes away with the other build tools (build_files.py). Node, which the compiler asks for, is the app's own
(node_runtime.py).
"""
import os
from pathlib import Path
import tarfile

import pinned_tool
from core import REPO
from pinned_tool import PinnedTool

# The package's name for what it is made of (web/wasm/toolchain.py package): tests/test_draw_tools.py holds the two together.
VERSION = '6.0.10-9.6.0-7.4.3'
# What platform.machine() says, and the SHA-256 and size in bytes of its package (what the workflow prints).
BUILDS = {
    'aarch64': ('fe993577b2e9048d2134b041403ac1f0df1772ec3b6130e7180165a47f6539ed', 64454600),
    'x86_64': ('636791fc557620262a81f686199a57a0ccf76a5a66e1bab37d88e72aaa56d99d', 71237012),
}
URL = os.environ.get('ESP_SCREENS_DRAW_TOOLS') or f'{REPO}/releases/download/draw-tools'
FOLDER = 'draw_tools'


class DrawTools(PinnedTool):
    NAME, FROM, PREFIX, ROOM = 'the drawing tools', 'GitHub', 'tools-', 700 << 20

    def __init__(self, data, machine=None, url=URL):
        machine = machine or pinned_tool.machine()
        build = (machine, *BUILDS[machine]) if machine in BUILDS else None
        # A package's name carries the start of its SHA-256: another one of the same versions is another file.
        super().__init__(Path(data) / FOLDER, VERSION, build,
                         f'{url}/draw-tools-{VERSION}-{machine}-{build[1][:12]}.tar.xz' if build else '')

    def there(self):
        return (self.file / '.emscripten').is_file()

    def environment(self, node, work):
        """What the build runs with: these tools and nothing of the app's own. The compiler writes in `work` alone."""
        home = self.file
        return {'PATH': f'{home}/upstream/emscripten:{home}/upstream/bin:{os.environ.get("PATH", os.defpath)}',
                'HOME': str(work), 'TMPDIR': str(work), 'LANG': 'C.UTF-8', 'PYTHONDONTWRITEBYTECODE': '1',
                'EM_CONFIG': str(home / '.emscripten'), 'EM_CACHE': str(home / 'upstream/emscripten/cache'),
                'PREVIEW_CACHE': str(home / 'cache'), 'DRAW_NODE': node}

    def unpack(self, archive):
        """Beside its place first, so what stands there is whole."""
        beside = self.folder / 'unpacking'
        self.forget(beside)
        try:
            with tarfile.open(archive, 'r:xz') as held:
                held.extractall(beside, filter='data')
            if not (beside / '.emscripten').is_file():
                raise ValueError('there are no tools in it')
            self.forget(self.file)
            beside.rename(self.file)
        finally:
            self.forget(beside)

    async def try_it(self):
        code, said = await self.says(str(self.file / 'upstream/bin/clang'), '--version')
        if code:
            raise OSError(f'it does not run here: {said[:200]}')
