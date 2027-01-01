"""Drawing a plugin on this machine: its own code built into the module the editor's preview loads
(docs/EMULATOR_ARCHITECTURE.md, "Drawing a plugin on this machine").

The plugins repository publishes a module of every release it lists. A plugin from a folder, a link or a branch has none,
so the editor shows its tile by its name. Here a person asks for it: the same build the repository runs
(web/wasm/build_plugin.py, which the app carries as draw_kit/) makes the module from the plugin's own files.

- It waits in the one build line (build_queue.py, kind `drawing`): a small machine does one heavy thing at a time.
- It is made once. Its name says what it was made of (`drawn_key`: the commit, or a folder's files), so a plugin that
  changed has no drawing again and the editor offers it again. What no plugin here is any more is removed (`tidy_drawn`).
- None of the plugin's code runs here: it is compiled, checked as every module is (plugin_module.fits), and runs in the
  browser. The compiler gets an environment without anything of the app's own (DrawTools.environment).
- What goes wrong is said in one sentence a person can do something with (`reason`); the compiler's words are in the log.
"""
import asyncio
import hashlib
import io
import logging
import os
from pathlib import Path
import re
import shutil
import signal
import sys
import tarfile
import tempfile

import atomic
import build_memory
import plugin_module
from i18n import REQUEST_LANGUAGE, t
from pinned_tool import NoRoom
from plugins.known import GITHUB_LINK, read_folder, read_whole

LOG = logging.getLogger('plugins')

KIT = Path(__file__).resolve().parents[1] / 'draw_kit'
DRAWN = 'drawn'
# What the build reads of a plugin's folder (build_plugin.py): another picture or README is no other drawing.
PARTS = ('tessera-plugin.yaml', 'plugin.yaml', 'translations/*.json', 'components/**/*')
# One compiler at a time takes about 110 MB (a Home Assistant Yellow, 2027-01-01); beside it the machine keeps some.
NEED_MB = 400
SECONDS = 20 * 60
CODE_MAX = 16 << 20         # a plugin's own folder
ARCHIVE_MAX = 200 << 20     # the repository it lies in
ARCHIVE = 'https://codeload.github.com/{owner}/{repo}/tar.gz/{ref}'
STEP = re.compile(r'\[(\d+)/(\d+)\] ')
# How far a drawing is at the start of each step, in percent.
AT = {'tools': 0, 'code': 40, 'build': 45, 'check': 98}


class Undrawable(ValueError):
    """Why there is no drawing, as the page says it. `lasting`: asking again gives the same."""

    def __init__(self, key, lasting=False, **words):
        super().__init__(t(f'addon.errors.plugins.draw.{key}', **words))
        self.key, self.lasting = key, lasting


def parts_of(folder):
    """{name: file} of what a drawing of this folder is made of."""
    return {path.relative_to(folder).as_posix(): path for pattern in PARTS for path in folder.glob(pattern)
            if path.is_file() and not path.is_symlink() and '__pycache__' not in path.parts}


def copy_parts(folder, to):
    """The folder as it is now, so a file saved during the build is not half in it."""
    for name, path in parts_of(folder).items():
        (to / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, to / name)


def unpack_code(body, path, to):
    """A plugin's folder out of its repository's archive (GitHub puts everything in one folder of its own)."""
    inside = '' if path in ('', '.') else path.strip('/') + '/'
    taken = 0
    with tarfile.open(fileobj=io.BytesIO(body), mode='r:gz') as held:
        for member in held:
            name = member.name.partition('/')[2]
            if not member.isfile() or not name.startswith(inside):
                continue
            name = name[len(inside):]
            if '..' in name.split('/') or not any(Path(name).full_match(pattern) for pattern in PARTS):
                continue
            taken += member.size
            if taken > CODE_MAX:
                raise Undrawable('too_large', lasting=True)
            (to / name).parent.mkdir(parents=True, exist_ok=True)
            (to / name).write_bytes(held.extractfile(member).read())
    if not (to / 'tessera-plugin.yaml').is_file():
        raise Undrawable('no_code')


class Drawing:
    """A trait of Plugins."""

    # ---- what there is ----
    def drawn_key(self, entry):
        """What a drawing of this plugin is made of, as one word: its commit, or what its folder holds now."""
        if entry.folder is None:
            return hashlib.sha256(f'{entry.origin}@{entry.ref}'.encode()).hexdigest()[:16] if entry.ref else None
        files = sorted(parts_of(Path(entry.folder)).items())
        try:
            stamp = (str(entry.folder), tuple((name, path.stat().st_mtime_ns, path.stat().st_size) for name, path in files))
            kept = self.folder_keys.get(entry.id)
            if kept is None or kept[0] != stamp:   # the files are read only when one of them was written
                digest = hashlib.sha256()
                for name, path in files:
                    digest.update(name.encode() + b'\0' + hashlib.sha256(path.read_bytes()).digest())
                kept = self.folder_keys[entry.id] = (stamp, digest.hexdigest()[:16])
            return kept[1]
        except OSError:
            return None

    def drawn_file(self, entry, abi):
        key = self.drawn_key(entry)
        return self.data / DRAWN / f'{entry.id}-{key}-{abi}.wasm' if key else None

    def drawing_of(self, entry, abi):
        """What the editor says of a plugin without a module: {key, state, reason, log}. `can`: it may be asked for; `never`: it
        has nothing a browser can show; `failed`: it was tried, and the plugin has not changed since."""
        key, manifest = f'{entry.id}-{self.drawn_key(entry)}', entry.manifest
        if manifest.get('requires', {}).get('features') or manifest.get('provides'):
            return {'key': key, 'state': 'never', 'reason': t('addon.errors.plugins.draw.hardware')}
        failed = self.undrawn.get((entry.id, self.drawn_key(entry), abi))
        if failed:
            return {'key': key, **failed}
        if not self.can_draw():
            return {'key': key, 'state': 'never', 'reason': t('addon.errors.plugins.draw.machine')}
        return {'key': key, 'state': 'can'}

    def can_draw(self):
        tools = getattr(self.manager, 'draw_tools', None)
        return bool(tools and (tools.build or tools.there()))

    async def drawings_on(self, inbox, abi):
        """{plugin: what drawing_of says} of the plugins of a screen whose own code the preview does not have."""
        have = {module['id'] for module in await self.modules_on(inbox, abi)}
        found = {}
        for record in self.store.of(inbox) if inbox else []:
            entry = self.entry_for(record)
            if entry is not None and entry.id not in have and not self.blocked_record(record):
                found[entry.id] = self.drawing_of(entry, abi)
        return found

    # ---- asking ----
    async def draw(self, plugin, inbox, abi):
        """Have a plugin drawn, as this screen runs it: the build of the line that does it, or None when there is one."""
        entry = self.known(plugin, inbox)
        if entry is None:
            raise Undrawable('gone')
        if abi != await self.kit_number():
            raise Undrawable('other_editor')   # a page opened before the app was updated
        kept, key = self.drawn_file(entry, abi), f'{entry.id}-{self.drawn_key(entry)}'
        if kept is not None and kept.is_file():
            return None
        said = self.drawing_of(entry, abi)
        if said['state'] == 'never':
            raise Undrawable('hardware' if self.can_draw() else 'machine', lasting=True)
        line = self.manager.build_queue
        return line.drawing(key) or line.add(
            'drawing', None, lambda build: self._draw(build, entry, abi), action='draw', attended=True,
            draws={'plugin': entry.id, 'name': entry.text('name', REQUEST_LANGUAGE.get()), 'version': entry.version, 'key': key})

    async def kit_number(self):
        """The number of the preview the kit builds for: this app's own editor's (toolchain.plugin_abi)."""
        if self.kit_abi is None:
            code = 'import sys; sys.path.insert(0, sys.argv[1]); import toolchain; print(toolchain.plugin_abi())'
            process = await asyncio.create_subprocess_exec(sys.executable, '-IBc', code, str(KIT / 'web/wasm'),
                                                           stdout=asyncio.subprocess.PIPE, env={})
            self.kit_abi = (await process.communicate())[0].decode().strip() or None
        return self.kit_abi

    # ---- its steps, in the build line ----
    async def _draw(self, build, entry, abi):
        key = (entry.id, self.drawn_key(entry), abi)
        self.undrawn.pop(key, None)
        with tempfile.TemporaryDirectory(prefix='draw-', ignore_cleanup_errors=True) as work:
            try:
                await self._drawn(build, entry, abi, Path(work))
            except Undrawable as error:
                self.undrawn[key] = {'state': 'failed', 'reason': error.args[0], 'again': not error.lasting, 'log': build.log}
                raise
        return 'success'

    def _at(self, build, step, share=0.0):
        """Where a drawing is: its step, and how far it is through the whole."""
        after = [*AT.values(), 100][list(AT).index(step) + 1]
        start = AT['tools'] if build.fetches else AT['code']   # nothing to fetch: the whole is the rest
        percent = round(100 * (AT[step] + (after - AT[step]) * share - start) / (100 - start))
        if (build.phase, build.percent) != (step, percent):
            build.phase, build.percent = step, percent
            self.manager.build_queue.changed()

    async def _drawn(self, build, entry, abi, work):
        line = self.manager.build_queue
        room = self.manager.build_room()['free_mb']
        line.say(build, f'Drawing {entry.id} {entry.version} for the editor, {room or "?"} MB of memory free.')
        if room is not None and room < NEED_MB:
            raise Undrawable('memory', free=room, need=NEED_MB)
        node = await self._tools(build)
        self._at(build, 'code')
        folder = work / 'plugin'
        folder.mkdir()
        if entry.folder is not None:
            await asyncio.to_thread(copy_parts, Path(entry.folder), folder)
            entry = await asyncio.to_thread(read_folder, folder)   # what was copied, also when it was saved a moment ago
        else:
            await asyncio.to_thread(unpack_code, await self._code(entry), entry.path, folder)
        made = work / 'module.wasm'
        self._at(build, 'build')
        await self._compile(build, entry, folder, made, node, work)
        self._at(build, 'check')
        body = await asyncio.to_thread(made.read_bytes)
        why = plugin_module.fits(body, entry.id, entry.version, abi)
        if why:
            line.say(build, f'The drawing is not loaded: {why}.')
            raise Undrawable('refused', lasting=True)
        kept = self.drawn_file(entry, abi)
        try:
            kept.parent.mkdir(parents=True, exist_ok=True)
            await asyncio.to_thread(atomic.write_bytes, kept, body)
        except OSError as error:
            line.say(build, f'Not kept: {error}')
            raise Undrawable('disk') from None
        self.tidy_drawn(abi, kept.name)
        line.say(build, f'Drawn: {len(body)} bytes.')

    async def _tools(self, build):
        """The tools are in, fetched now when this is the first drawing. The Node to run."""
        line = self.manager.build_queue
        wanted = [tool for tool, there in ((self.manager.draw_tools, self.manager.draw_tools.there()),
                                           (self.manager.node, self.manager.node.path())) if not there]
        build.fetches = bool(wanted)
        for nth, tool in enumerate(wanted):
            line.say(build, f'Fetching {tool.NAME}, once.')
            tool.failed_at = None   # a person asks: not put off for an earlier try
            why = tool.want()
            while tool.task is not None and not tool.task.done():
                self._at(build, 'tools', (nth + tool.percent() / 100) / len(wanted))
                await asyncio.wait([tool.task], timeout=1)
            why = why or tool.why
            if why:
                line.say(build, f'Not fetched: {why}.')
                raise Undrawable('disk' if isinstance(tool.error, NoRoom) else 'tools')
        return self.manager.node.path()

    async def _code(self, entry):
        """The repository of a plugin at the commit it is pinned to."""
        import aiohttp
        found = GITHUB_LINK.match(entry.repo or '')
        if not found or not re.fullmatch(r'[0-9a-f]{40}', entry.ref or ''):
            raise Undrawable('no_code')
        url = ARCHIVE.format(owner=found.group(1), repo=found.group(2), ref=entry.ref)
        limit = aiohttp.ClientTimeout(total=300, sock_connect=15, sock_read=30)
        try:
            async with aiohttp.ClientSession(timeout=limit, headers={'User-Agent': self.fetcher.user_agent}) as http, \
                    http.get(url) as response:
                if response.status != 200:
                    raise Undrawable('no_code')
                return await read_whole(response, ARCHIVE_MAX)
        except (aiohttp.ClientError, asyncio.TimeoutError):
            raise Undrawable('internet') from None
        except ValueError as error:
            raise error if isinstance(error, Undrawable) else Undrawable('too_large', lasting=True) from None

    async def _compile(self, build, entry, folder, made, node, work):
        """build_plugin.py on the copied folder, after everything else on this machine (nice), with what it says in the log."""
        line, last = self.manager.build_queue, ''
        process = await asyncio.create_subprocess_exec(
            'nice', '-n', '15', sys.executable, '-B', str(KIT / 'web/wasm/build_plugin.py'), str(folder), '--out', str(made),
            cwd=work, env=self.manager.draw_tools.environment(node, work), stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.STDOUT, limit=1 << 20, start_new_session=True)
        killed = False
        try:
            async with asyncio.timeout(SECONDS):
                async for raw in process.stdout:
                    last = raw.decode('utf-8', 'replace').rstrip().replace(str(work), '')
                    killed = killed or 'SIGKILL' in last or bool(build_memory.KILLED.search(last))   # emcc's word, and a compiler's
                    line.say(build, last)
                    step = STEP.match(last)
                    if step:
                        self._at(build, 'build', (int(step[1]) - 1) / int(step[2]))
                code = await process.wait()
        except TimeoutError:
            raise Undrawable('slow') from None
        finally:
            if process.returncode is None:   # cancelled, or too slow: the compiler goes with it
                os.killpg(process.pid, signal.SIGKILL)
                await process.wait()
        if code == 2:
            raise Undrawable('unfit', lasting=True)
        if code:
            raise Undrawable('memory_out' if killed else 'code', lasting=not killed)

    # ---- what is kept ----
    def tidy_drawn(self, abi=None, made=None):
        """Removes the drawings of what no plugin here is any more: an older version, a plugin that went, another preview."""
        entries = [self.entry_for(record) for records in self.store.everywhere().values() for record in records]
        keep = {f'{entry.id}-{self.drawn_key(entry)}' for entry in [*entries, *self.folders.values(), *self.links.values()] if entry}
        try:
            for path in (self.data / DRAWN).glob('*.wasm'):
                name, _, number = path.stem.rpartition('-')
                if path.name != made and (name not in keep or (abi and number != abi)):
                    path.unlink(missing_ok=True)
        except OSError as error:
            LOG.warning('Drawings not tidied: %s', error)
