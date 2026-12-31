"""Boards of someone's own (docs/OWN_BOARDS.md): added with a link, from a folder or from a zip someone sent, read, kept,
and offered beside Tessera's.

What is kept of a board is its two texts as they were read, so a screen is built from what the person saw, also when the
maker's page is gone. From them follows its shape (tools/own_board.py, the same code that writes boards.json), which goes
into core.SHAPES: from there on New screen, the editor and the builds know it as any other board. The app itself runs
nothing of a board; its shape is worked out in a process of its own, without the app's environment.

A screen gets a copy of its board file beside its YAML (`<name>.board.yaml`, firmware/sidecars.py), and keeps it until
someone updates that screen. tests/test_own_boards.py."""
import asyncio
import hashlib
import io
import json
import logging
import lzma
import os
import sys
import tempfile
import time
import zipfile
import zlib
from pathlib import Path

import aiohttp

import atomic
import board_file
from community_boards import changes_since
from core import REPO, SHAPES
from i18n import t
from plugins.github import GitHubLink, NotThere

LOG = logging.getLogger('screen_manager')
APP = Path(__file__).resolve().parent
KIT = APP / 'board_kit'
FOLDER = 'tessera-boards'
VERSION = 1
SHAPE_SECONDS = 180
LINK_TTL = 60 * 60
# A zip someone sends: two small texts, and whatever pictures or notes they left in, which stay unread.
ZIP_FILES = 200
# The app's own files the helper package needs beside the kit: what a board is checked with.
HELPER_FILES = ('board_file.py', 'alert_layout.py', 'board_steps.py', 'plugin_manifest.py', 'atomic.py')
HELPER = 'tessera-board-helper'


def digest(record):
    """Which board file a screen has: its texts, short. Not the version alone, which a folder keeps while it changes."""
    return hashlib.sha256((record['description'] + '\0' + record['board']).encode()).hexdigest()[:12]


def kit_stamp():
    """What the shapes were worked out with: a new app may have other sizes, so they are worked out again."""
    found = hashlib.sha256()
    for path in sorted(KIT.rglob('*')):
        if path.is_file() and path.suffix in ('.yaml', '.py') and 'board_helper' not in path.parts:
            found.update(path.read_bytes())
    return found.hexdigest()[:16]


async def shape_of(description, board):
    """The shape of a board from its texts (tools/own_board.py); ValueError with what is wrong with it."""
    about = board_file.description(description)
    with tempfile.TemporaryDirectory(prefix='tessera-board-') as folder:
        (Path(folder) / board_file.DESCRIPTION).write_text(description, encoding='utf-8')
        (Path(folder) / about['file']).write_text(board, encoding='utf-8')
        env = {'PATH': os.environ.get('PATH', ''), 'PYTHONPATH': str(APP), 'PYTHONDONTWRITEBYTECODE': '1', 'PYTHONUTF8': '1'}
        process = await asyncio.create_subprocess_exec(sys.executable, str(KIT / 'tools/own_board.py'), 'shape', folder, env=env,
                                                       cwd=folder, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.PIPE)
        try:
            out, said = await asyncio.wait_for(process.communicate(), SHAPE_SECONDS)
        except (TimeoutError, asyncio.CancelledError):
            process.kill()
            await process.wait()
            raise
    if process.returncode:
        lines = said.decode(errors='replace').strip().splitlines()
        raise board_file.BoardError(lines[-1][:300] if lines else 'unreadable')
    return json.loads(out)


class BoardLink(GitHubLink):
    """A board from GitHub: its newest release, or a branch, pinned to the commit it was read at (plugins/github.py)."""

    async def texts(self):
        try:
            await self.read_repository()
            await self.find_commit()
            description = await self.file(board_file.DESCRIPTION)
        except NotThere:
            if self.sha and await self.is_plugin():
                raise ValueError(t('addon.errors.boards.is_plugin')) from None
            raise ValueError(t('addon.errors.boards.not_found')) from None
        about = board_file.description(description)
        try:
            return description, await self.file(about['file'])
        except NotThere:
            raise board_file.BoardError(f'{about["file"]} is missing') from None

    async def is_plugin(self):
        try:
            return bool(await self.file('tessera-plugin.yaml'))
        except NotThere:
            return False

    def origin(self):
        return {'source': 'branch' if self.branch else 'link', 'repo': f'https://github.com/{self.owner}/{self.repo}',
                'path': self.path, 'ref': self.sha, 'branch': self.branch}


def from_folder(folder):
    folder = Path(folder)
    if folder.is_symlink() or not (folder / board_file.DESCRIPTION).is_file():
        raise ValueError(t('addon.errors.boards.not_found'))
    description = _text(folder / board_file.DESCRIPTION)
    return description, _text(folder / board_file.description(description)['file'])


def _text(path):
    if path.is_symlink() or not path.is_file():
        raise board_file.BoardError(f'{path.name} is missing')
    if path.stat().st_size > board_file.FILE_MAX:
        raise board_file.BoardError(f'{path.name} is larger than {board_file.FILE_MAX // 1024} KB')
    return path.read_text(encoding='utf-8')


def from_zip(data):
    """The two texts in a zip, at its top or in a folder of it; nothing is unpacked to disk."""
    try:
        with zipfile.ZipFile(io.BytesIO(data)) as found:
            if len(found.infolist()) > ZIP_FILES:
                raise ValueError(t('addon.errors.boards.zip'))
            named = [item for item in found.infolist() if item.filename.rsplit('/', 1)[-1] == board_file.DESCRIPTION
                     and '__MACOSX' not in item.filename]
            if len(named) != 1:
                raise ValueError(t('addon.errors.boards.zip'))

            def text(name):
                try:
                    item = found.getinfo(name)
                except KeyError:
                    raise board_file.BoardError(f'{name.rsplit("/", 1)[-1]} is missing') from None
                if item.file_size > board_file.FILE_MAX:
                    raise board_file.BoardError(f'{item.filename} is larger than {board_file.FILE_MAX // 1024} KB')
                return found.read(item).decode('utf-8')
            description = text(named[0].filename)
            beside = named[0].filename[:-len(board_file.DESCRIPTION)]
            return description, text(beside + board_file.description(description)['file'])
    # What is damaged shows in the list of files (BadZipFile) or only when a file is unpacked (the others).
    except (zipfile.BadZipFile, zlib.error, lzma.LZMAError, EOFError, RuntimeError, NotImplementedError, UnicodeDecodeError):
        raise ValueError(t('addon.errors.boards.zip')) from None


class OwnBoards:
    """`ask(url, text=False)`: a question to GitHub (plugins.Shelf._github). `community`: the list of the boards other
    people keep up (community_boards.py), or None."""

    def __init__(self, data, config, firmware, ask, community=None):
        self.data, self.config, self.firmware, self.ask = Path(data) / 'own_boards', Path(config), firmware, ask
        self.community = community
        self.records, self.checked = {}, {}
        firmware.own_board = self.screen_file
        for path in sorted(self.data.glob('*.json')) if self.data.is_dir() else ():
            try:
                record = json.loads(path.read_text(encoding='utf-8'))
                if record.get('version') == VERSION and path.stem == record['shape']['board']:
                    self._take(record)
            except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
                LOG.warning('The added board %s could not be read (%s)', path.stem, error)

    # ----- What there is

    def _take(self, record):
        key = record['shape']['board']
        self.records[key] = record
        where = {name: record.get(name) for name in ('source', 'repo', 'path', 'ref', 'branch', 'folder', 'maintainer')}
        shape = json.loads(json.dumps(record['shape']))
        shape['catalog']['own'] = {'key': key, **shape['own'], **where, 'link': self.link(record)}
        SHAPES[key] = shape

    @staticmethod
    def link(record):
        """The maker's page on GitHub, where questions and problems go."""
        if not record.get('repo'):
            return None
        return record['repo'] if record.get('path') in (None, '', '.') else f'{record["repo"]}/tree/{record["ref"]}/{record["path"]}'

    def record(self, key):
        if key not in self.records:
            raise ValueError(t('addon.errors.boards.unknown'))
        return self.records[key]

    def users(self, key):
        """The YAML files of the screens on this board."""
        return [file for file, meta in self.firmware.profile_names().items() if meta.get('package') == key]

    def folders(self):
        """The folders someone could add: tessera-boards/<name>/ beside the ESPHome folder."""
        root = self.config.parent / FOLDER
        return sorted(path.name for path in root.iterdir() if (path / board_file.DESCRIPTION).is_file()
                      and not path.is_symlink()) if root.is_dir() else []

    # ----- Adding, reading again, forgetting

    async def add(self, asked):
        """{'url', 'branch'}, {'folder'} or {'community'}, an id of the list: the board there, read, checked and kept."""
        if not isinstance(asked, dict):
            raise ValueError(t('addon.errors.boards.not_found'))
        return await self._keep(*await self._read(asked))

    async def add_zip(self, data):
        return await self._keep(self._sound(from_zip, data), {'source': 'file'})

    async def _read(self, asked):
        if asked.get('folder'):
            name = Path(str(asked['folder']).rstrip('/')).name
            if name not in self.folders():
                raise ValueError(t('addon.errors.boards.no_folder', folder=f'{FOLDER}/{name}'))
            return self._sound(from_folder, self.config.parent / FOLDER / name), {'source': 'folder', 'folder': name}
        listed = self.community.entry(str(asked['community'])) if asked.get('community') and self.community else None
        try:
            if listed:
                return await self._listed(listed), {'source': 'index', 'repo': listed['repo'], 'path': listed['path'],
                                                    'ref': listed['sha'], 'branch': None, 'maintainer': listed['maintainer']}
            link = BoardLink(self.ask, asked.get('url'), branch=asked.get('branch'), path=asked.get('path'))
            return await link.texts(), link.origin()
        except board_file.BoardError as error:
            raise ValueError(t('addon.errors.boards.invalid', why=str(error))) from None
        except (aiohttp.ClientError, OSError, TimeoutError):
            raise ValueError(t('addon.errors.plugins.link_rate')) from None

    async def _listed(self, entry):
        """The two texts of a board of the community list, at the commit the list names: the one that was built."""
        if why := self.community.stopped(entry['id'], entry['sha']):
            raise ValueError(why)
        try:
            description = await self.ask(self.community.address(entry, board_file.DESCRIPTION), text=True)
            about = board_file.description(description)
            board = await self.ask(self.community.address(entry, about['file']), text=True)
        except NotThere:
            raise ValueError(t('addon.errors.boards.not_found')) from None
        if about['id'] != entry['id']:
            raise ValueError(t('addon.errors.boards.other_id'))
        return description, board

    @staticmethod
    def _sound(read, given):
        try:
            return read(given)
        except (board_file.BoardError, UnicodeDecodeError, OSError) as error:
            raise ValueError(t('addon.errors.boards.invalid', why=str(error)[:300])) from None

    async def _keep(self, texts, origin):
        description, board = texts
        try:
            shape = await shape_of(description, board)
        except board_file.BoardError as error:
            raise ValueError(t('addon.errors.boards.invalid', why=str(error))) from None
        except TimeoutError:
            raise ValueError(t('addon.errors.boards.slow')) from None
        key, before = shape['board'], self.records.get(shape['board'])
        # An id is its maker's: another board under it would change the screens that run the first one.
        same_maker = origin['source'] != 'file' or before and before['shape']['own']['maker'] == shape['own']['maker']
        if before and (self._origin(before) != self._origin(origin) or not same_maker):
            raise ValueError(t('addon.errors.boards.taken', name=self.name(before)))
        record = {'version': VERSION, 'description': description, 'board': board, 'shape': shape, 'kit': kit_stamp(),
                  'added': int(time.time()), **origin}
        self._save(record)
        return self.view(key)

    @staticmethod
    def _origin(record):
        return record['source'] == 'file', record.get('folder'), str(record.get('repo') or '').lower(), record.get('path')

    @staticmethod
    def name(record):
        return f'{record["shape"]["catalog"]["name"]} {record["shape"]["catalog"]["model"]}'

    def _save(self, record):
        self.data.mkdir(parents=True, exist_ok=True)
        atomic.write_json(self.data / f'{record["shape"]["board"]}.json', record)
        self._take(record)

    async def refresh(self, key, force=False):
        """The board as its maker has it now: a newer release or commit, or the folder as it stands. A zip has no newer
        one but the next zip. True when it changed."""
        record = self.record(key)
        if record['source'] == 'index':
            await self.community.refresh(force)
            listed = self.community.listed_as(record)
            # Not in the list any more, or nothing newer in it: the board stays what it is.
            return bool(listed and listed['sha'] != record['ref'] and await self._renew(key, record, {'community': listed['id']}))
        if record['source'] == 'file' or (not force and time.monotonic() - self.checked.get(key, -LINK_TTL) < LINK_TTL
                                          and record['source'] != 'folder'):
            return False
        self.checked[key] = time.monotonic()
        asked = {'folder': record['folder']} if record['source'] == 'folder' else \
            {'url': record['repo'], 'path': record['path'], 'branch': record.get('branch')}
        return await self._renew(key, record, asked)

    async def _renew(self, key, record, asked):
        texts, origin = await self._read(asked)
        if list(texts) == [record['description'], record['board']]:
            return False
        if board_file.PREFIX + board_file.description(texts[0])['id'] != key:
            raise ValueError(t('addon.errors.boards.other_id'))
        await self._keep(texts, origin)
        return True

    async def recompute(self):
        """At the start of a new app: every board's shape again, with this app's sizes and firmware. One that no longer
        reads keeps the shape it had, so its screens stay what they are."""
        stamp = kit_stamp() if self.records else None
        for record in list(self.records.values()):
            if record.get('kit') == stamp:
                continue
            try:
                self._save({**record, 'shape': await shape_of(record['description'], record['board']), 'kit': stamp})
            except (ValueError, OSError, TimeoutError) as error:
                LOG.warning('The added board %s does not read with this app (%s)', self.name(record), error)

    def forget(self, key):
        record = self.record(key)
        if used := self.users(key):
            raise ValueError(t('addon.errors.boards.in_use', screens=', '.join(name.removesuffix('.yaml') for name in used)))
        (self.data / f'{key}.json').unlink(missing_ok=True)
        del self.records[key]
        SHAPES.pop(key, None)
        LOG.info('Forgot the added board %s', self.name(record))

    # ----- For a screen

    def screen_file(self, key):
        """The board file a screen of this board gets beside its YAML; its first line says which one it is."""
        record = self.record(key)
        about = record['shape']['own']
        return (f'# Tessera: {key} {about["version"]} {digest(record)}\n'
                '# The board this screen is on, made by someone else (docs/OWN_BOARDS.md). Tessera writes this file; changes go in\n'
                '# the Override YAML.\n' + board_file.for_screen(record['board'], REPO, record['shape'].get('hotspot', True)))

    def view(self, key):
        return dict(SHAPES[key]['catalog']['own'])

    def held(self, key, profile, updating=False):
        """Why a screen on this board is offered no update now, or None (community_boards.CommunityBoards.held). `updating`:
        the update takes the newest board along."""
        if self.community is None or key not in self.records:
            return None
        return self.community.held(self.records[key], behind=not updating and self._behind(self.records[key], profile))

    def _behind(self, record, profile):
        """Whether the screen was built from another file than the one kept now."""
        words = self.firmware.board_line(profile).split()
        return len(words) == 5 and words[4] != digest(record)

    def on_screen(self, key, profile):
        """What a screen runs of its board against what is kept: {'version', 'newest', 'update', 'held', 'changes'}."""
        record = self.record(key)
        words = self.firmware.board_line(profile).split()
        version, listed = words[3] if len(words) == 5 else '', self.community and self.community.listed_as(record)
        return {**self.view(key), 'version': version, 'newest': record['shape']['own']['version'], 'held': self.held(key, profile, updating=True),
                'update': self._behind(record, profile),
                'changes': changes_since(listed['changelog'], version) if listed and version else []}


# ----- The package to make one with

def helper_zip(version, ref):
    """The board helper as a zip (docs/OWN_BOARDS.md, "The helper package"): the guide for a person and for an AI such as
    Claude Code, a board to start from, the probe, every board Tessera ships as an example, and the check this app does."""
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, 'w', zipfile.ZIP_DEFLATED) as out:
        def put(name, data):
            entry = zipfile.ZipInfo(f'{HELPER}/{name}', date_time=(2026, 1, 1, 0, 0, 0))
            entry.compress_type, entry.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            out.writestr(entry, data)
        for path in sorted(KIT.rglob('*')):
            name = path.relative_to(KIT).as_posix()
            if path.is_file() and '__pycache__' not in path.parts:
                data = path.read_bytes()
                if name.startswith('board_helper/'):
                    name = name.removeprefix('board_helper/').replace('dot-claude/', '.claude/')
                    # The list a board is put in belongs to the Tessera it was made with (docs/OWN_BOARDS.md).
                    words = {b'{{ESPHOME}}': version, b'{{REF}}': ref, b'{{PLUGINS_BRANCH}}': 'dev' if ref == 'dev' else 'main'}
                    for word, value in words.items():
                        data = data.replace(word, value.encode())
                put(name, data)
        for name in HELPER_FILES:
            put(f'screen_manager/app/{name}', (APP / name).read_bytes())
    return buffer.getvalue(), f'{HELPER}.zip'
