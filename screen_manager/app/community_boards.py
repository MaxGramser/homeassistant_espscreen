"""The boards other people made and keep up (docs/OWN_BOARDS.md, "On the Boards page"): the list the plugins repository
publishes, community-boards.json, and the photo of each.

The list is a description: the app runs nothing of it, and a board someone chooses is read from its maker's repository at
the commit the list names, checked and kept by own_boards.py as any board of one's own. The list names only releases that
were built. Without the internet, or with a list that does not read, the last good one stays and every screen keeps its
board. tests/test_community_boards.py."""
import json
import logging
import re
import time
from io import BytesIO
from pathlib import Path

import atomic
import board_file
import core
from i18n import t
from plugins.known import GITHUB_LINK, GITHUB_RAW, version_tuple

LOG = logging.getLogger('screen_manager')
URL = 'https://raw.githubusercontent.com/MaxGramser/tessera-plugins/{branch}/community-boards.json'
FORMAT = 1
LIST_MAX, PHOTO_MAX = 4 * 1024 * 1024, 2 * 1024 * 1024
PHOTO_SIDE = 4000
TTL = 10 * 60
PHOTOS = {'photo.jpg': ('JPEG', 'image/jpeg'), 'photo.png': ('PNG', 'image/png')}
COMMIT = re.compile(r'[0-9a-f]{40}')
FOLDER = re.compile(r'\.|[A-Za-z0-9_.-]+(/[A-Za-z0-9_.-]+)*')
HEADING = re.compile(r'(?m)^## \[?v?(\d+(?:\.\d+){0,2})\b[^\n]*$')
GLASS = ('width', 'height', 'columns', 'rows', 'inch')


def entry_of(raw):
    """One board of the list as the app keeps it; ValueError, KeyError or TypeError when it is not whole."""
    release, about, glass = raw['release'], raw['about'], raw['glass']
    link, path = GITHUB_LINK.match(raw['repo']), raw.get('path') or '.'
    if not (board_file.ID.fullmatch(raw['id']) and link and COMMIT.fullmatch(release['sha']) and FOLDER.fullmatch(path)
            and '..' not in path.split('/') and raw['photo'] in PHOTOS):
        raise ValueError('its id, its place or its commit does not read')
    lists = {name: [str(line) for line in about[name]] for name in ('works', 'does_not_work', 'not_tested')}
    return {'id': raw['id'], 'key': board_file.PREFIX + raw['id'], 'repo': f'https://github.com/{link[1]}/{link[2]}', 'path': path,
            'maintainer': str(raw['maintainer']), 'photo': raw['photo'], 'sha': release['sha'], 'version': str(release['version']),
            'date': str(release.get('date') or ''), 'name': str(about['name']), 'model': str(about['model']), **lists,
            'chip': str(raw.get('chip') or ''), 'touch': str(raw.get('touch') or ''),
            'glass': {name: float(glass[name]) if name == 'inch' else int(glass[name]) for name in GLASS},
            'changelog': str(raw.get('changelog') or ''), 'built': str((raw.get('built') or {}).get('tessera') or ''),
            'waits': str((raw.get('waits') or {}).get('tessera') or ''), 'since': str((raw.get('since') or {}).get('tessera') or '')}


def changes_since(changelog, version):
    """What a maker wrote of every version after `version`, newest first."""
    parts = HEADING.split(changelog)
    return [{'version': found, 'text': text.strip()} for found, text in zip(parts[1::2], parts[2::2], strict=True)
            if version_tuple(found) > version_tuple(version)]


def photo_type(body, name):
    """The media type of a photo the Boards page may show, else None; only its header is read."""
    kind, media = PHOTOS[name]
    try:
        from PIL import Image
        with Image.open(BytesIO(body)) as picture:
            return media if picture.format == kind and max(picture.size) <= PHOTO_SIDE else None
    except Exception:
        return None


class CommunityBoards:
    """`read(url, kept, limit)`: a file of the plugins repository with its ETag, None when it did not change or could not
    be read (plugins.Shelf._read_repository_file). `fetch(url, limit)`: the bytes at an address."""

    def __init__(self, data, read, fetch):
        self.file, self.photos = Path(data) / 'community_boards.json', Path(data) / 'community_boards'
        self.read, self.fetch = read, fetch
        self.boards, self.blocked, self.asked, self.checked = {}, [], {}, None
        try:
            self._take(json.loads(self.file.read_text(encoding='utf-8')))
        except (OSError, ValueError):
            pass

    def _take(self, found):
        """Whether `found` is a list; one board in it that does not read is left out, the rest stays."""
        if not isinstance(found, dict) or found.get('format') != FORMAT or not isinstance(found.get('boards'), list):
            return False
        boards = {}
        for raw in found['boards']:
            try:
                entry = entry_of(raw)
            except (ValueError, KeyError, TypeError, AttributeError) as error:
                LOG.warning('A board of the community list was left out (%s)', error)
                continue
            boards[entry['id']] = entry
        self.boards = boards
        self.blocked = [item for item in found.get('blocked') or [] if isinstance(item, dict)]
        return True

    async def refresh(self, force=False):
        """The list again when it is older than ten minutes: dev's for the dev app, main's while dev has none."""
        if not force and self.checked is not None and time.monotonic() - self.checked < TTL:
            return
        self.checked = time.monotonic()
        for branch in ('dev', 'main') if core.channel() == 'dev' else ('main',):
            kept = self.asked.setdefault(branch, {'etag': None})
            before = kept['etag']
            found = await self.read(URL.format(branch=branch), kept, LIST_MAX)
            if found is None and before:
                return   # the same as last time, or not to be read now
            if found is not None and self._take(found):
                try:
                    atomic.write_text(self.file, json.dumps(found))
                except OSError as error:
                    LOG.warning('The community boards were not kept (%s)', error)
                return

    def entry(self, ident):
        if ident not in self.boards:
            raise ValueError(t('addon.errors.boards.not_listed'))
        return self.boards[ident]

    def listed_as(self, record):
        """The entry a board someone added from the list follows, or None: the same id from the same place."""
        found = self.boards.get(str(record['shape']['board']).removeprefix(board_file.PREFIX))
        same = found and record.get('source') == 'index' and found['repo'].lower() == str(record.get('repo') or '').lower() \
            and found['path'] == (record.get('path') or '.')
        return found if same else None

    def stopped(self, ident, sha):
        """Why nobody may build this release, or None."""
        for item in self.blocked:
            if item.get('board') == ident and (item.get('sha') == sha or not item.get('sha')):
                return t('addon.errors.boards.blocked', why=str(item.get('reason') or '')[:200])
        return None

    def held(self, record, behind=False):
        """Why a screen on this board is offered no update now, or None: it was stopped, the Tessera of this app does not
        build for it yet, or (`behind`: the screen has an older release than is kept) this Tessera is only known to build with
        the newer one, so the two go together. The screen goes on as it is."""
        ident = str(record['shape']['board']).removeprefix(board_file.PREFIX)
        if record.get('source') == 'index' and (why := self.stopped(ident, record.get('ref'))):
            return why
        entry, version = self.listed_as(record), core.app_version()
        if not entry or not version:
            return None
        if entry['waits'] and version_tuple(version) >= version_tuple(entry['waits']):
            return t('addon.errors.boards.waits', maker=entry['maintainer'])
        if behind and entry['since'] and version_tuple(version) >= version_tuple(entry['since']):
            return t('addon.errors.boards.together', version=entry['version'])
        return None

    def view(self, added):
        """The list for the editor; `added`: the keys of the boards this app has already."""
        return [{**{name: value for name, value in entry.items() if name not in ('changelog', 'sha', 'photo')},
                 'link': self.link(entry), 'image': f'api/boards/community/{entry["id"]}/photo?v={entry["sha"][:12]}',
                 'changes': changes_since(entry['changelog'], '0')[:5], 'added': entry['key'] in added}
                for entry in self.boards.values() if not self.stopped(entry['id'], entry['sha'])]

    @staticmethod
    def link(entry):
        return entry['repo'] if entry['path'] == '.' else f'{entry["repo"]}/tree/{entry["sha"]}/{entry["path"]}'

    def address(self, entry, name):
        """Where a file of the board stands, at the commit the list names."""
        owner, repo = entry['repo'].split('/')[-2:]
        return GITHUB_RAW.format(owner=owner, repo=repo, ref=entry['sha'], path=name if entry['path'] == '.' else f'{entry["path"]}/{name}')

    async def photo(self, ident):
        """(bytes, media type) of a board's photo, kept per release; None when there is none to show."""
        entry = self.boards.get(ident)
        if entry is None:
            return None
        kept = self.photos / f'{ident}-{entry["sha"]}'
        try:
            body = kept.read_bytes()
        except OSError:
            body = await self.fetch(self.address(entry, entry['photo']), PHOTO_MAX)
        media = photo_type(body, entry['photo']) if body else None
        if media is None:
            return None
        if not kept.is_file():
            try:
                kept.parent.mkdir(parents=True, exist_ok=True)
                for old in kept.parent.glob(f'{ident}-{"[0-9a-f]" * 40}'):
                    old.unlink(missing_ok=True)
                kept.write_bytes(body)
            except OSError as error:
                LOG.warning('The photo of the board %s was not kept (%s)', ident, error)
        return body, media
