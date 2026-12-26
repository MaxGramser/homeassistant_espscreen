"""What a plugin is known by: its id, where it comes from and its version, with the manifest and texts of one
release."""
import json
import re
from pathlib import Path

import plugin_manifest as pm
import tile_icons
import yaml

GITHUB_LINK = re.compile(r'^https://github\.com/([A-Za-z0-9_.-]+)/([A-Za-z0-9_.-]+?)(?:\.git)?(?:/tree/([^/]+)(?:/(.+?))?)?/?$')
GITHUB_RAW = 'https://raw.githubusercontent.com/{owner}/{repo}/{ref}/{path}'

# How old the index may be before the next editor visit asks GitHub again: a conditional request (ETag) that costs
# nothing when it did not change, so a new release shows as an update within minutes.
INDEX_TTL = 10 * 60
FOLDER = 'tessera-plugins'

# A plugin's picture on the Plugins page: store.png beside its manifest, made with the plugins repository's
# tools/store_image.py or by hand (its docs/PUBLISHING.md). The app fetches it at the plugin's commit and serves it to
# the editor itself, as the editor shows no picture from another address.
STORE_IMAGE = 'store.png'
STORE_IMAGE_MAX = 1024 * 1024
PLUGIN_ICON = 'F0A66'         # puzzle-outline, for a plugin whose icon is not in Tessera's set


async def read_whole(response, limit):
    """The whole body of `response`, at most `limit` bytes (ValueError past it). content.read(n) is not this: it returns
    what has arrived so far, and a body in more than one piece came back cut off."""
    raw = bytearray()
    async for chunk in response.content.iter_chunked(65536):
        raw += chunk
        if len(raw) > limit:
            raise ValueError(f'larger than {limit} bytes')
    return bytes(raw)


def origin_of(repo, path='.'):
    """Where a plugin comes from as one text to compare: github.com/<owner>/<repo>, and /<folder> for one in a folder of
    its repository. Lowercase, without .git or a trailing slash, so one repository linked two ways is one origin. A plugin
    is known by its id (it lives in the firmware, the layouts and the secrets); its origin says which plugin of that id."""
    match = GITHUB_LINK.match(str(repo or '').strip())
    if not match:
        return str(repo or '').strip().lower().rstrip('/')
    folder = str(path or '.').strip('/')
    return f'github.com/{match.group(1).lower()}/{match.group(2).lower()}' + ('' if folder in ('', '.') else f'/{folder}')


def record_origin(record):
    """The origin of a plugin on a screen, from its record."""
    return 'folder' if record.get('source') == 'folder' else origin_of(record.get('repo'), record.get('path'))


def version_tuple(text):
    return tuple(int(n) for n in re.findall(r'\d+', str(text or ''))[:3])


def glyph(name):
    return tile_icons.GLYPHS.get(name) or PLUGIN_ICON


class Entry:
    """One plugin the app knows, from the index, a snapshot of an installed release, or a folder."""

    def __init__(self, raw, translations, readme, source, label, repo=None, path='.', ref=None, folder=None, status='ok',
                 repo_id=None, branch=None, date=None, changelog=None, image=None):
        self.raw, self.translations, self.readme = raw, translations, readme
        # STORE_IMAGE when the plugin has a picture for the Plugins page, else None.
        self.image = STORE_IMAGE if image == STORE_IMAGE else None
        self.source, self.label, self.repo, self.path, self.ref = source, label, repo, path or '.', ref
        self.folder, self.status = folder, status
        # GitHub's number of the repository (it follows a rename, and a new repository under an old name has another),
        # the branch a test follows (ref is then the commit it was pinned to), and the day of the release.
        self.repo_id, self.branch, self.date = repo_id, branch, date
        # Its CHANGELOG.md per language: a `## <version>` heading per release, newest first. The editor shows the lines
        # between the version a screen runs and the one on offer.
        self.changelog = changelog or {}
        # A folder someone is making is checked strictly (they hear about a topic this app does not know); the index and
        # a link are read leniently, so a newer plugins repository never hides a plugin.
        self.manifest = pm.check(raw, translations.get('en'), strict=source == 'folder')
        self.origin = 'folder' if source == 'folder' else origin_of(repo, path)
        self.id, self.version = self.manifest['id'], self.manifest['version']
        self.texts = pm.texts(self.manifest, translations)

    def text(self, key, language='en'):
        words = self.texts.get(key) or {}
        return words.get(language) or words.get(language.split('-')[0]) or words.get('en') or key

    def tile(self, tile_id):
        return next((tile for tile in self.manifest['tiles'] if tile['id'] == tile_id), None)

    def fetch(self, fetch_id):
        return next((fetch for fetch in self.manifest['fetch'] if fetch['id'] == fetch_id), None)

    def card(self, card_id):
        """A card of the manifest, or a popup's places for pictures (0.27, `popups`), which ask as a card's do (owner
        plugin_card): {id, pictures, popup: True}. A popup is shown for no entity, so it never has Home Assistant's
        pictures (Manager.plugin_place)."""
        found = next((card for card in self.manifest['cards'] if card['id'] == card_id), None)
        if found is None:
            popup = next((p for p in self.manifest.get('popups') or () if p['id'] == card_id), None)
            found = {**popup, 'popup': True} if popup else None
        return found

    def saver(self, saver_id):
        return next((saver for saver in self.manifest.get('savers') or () if saver['id'] == saver_id), None)

    def link(self):
        """The plugin's folder on GitHub, at its commit."""
        if not self.repo:
            return ''
        base = self.repo.rstrip('/').removesuffix('.git')
        return base if self.path in ('', '.') else f'{base}/tree/{self.ref or "main"}/{self.path}'

    def snapshot(self):
        return {'raw': self.raw, 'translations': self.translations, 'readme': self.readme, 'source': self.source,
                'label': self.label, 'repo': self.repo, 'path': self.path, 'ref': self.ref, 'repo_id': self.repo_id,
                'branch': self.branch, 'date': self.date, 'changelog': self.changelog, 'image': self.image}


def read_folder(folder):
    """An Entry from a plugin's folder on disk, or raises."""
    folder = Path(folder)
    raw = yaml.safe_load((folder / 'tessera-plugin.yaml').read_text(encoding='utf-8'))
    translations = {}
    for path in sorted((folder / 'translations').glob('*.json')):
        try:
            translations[path.stem] = json.loads(path.read_text(encoding='utf-8'))
        except ValueError:
            continue
    readme, changelog = {}, {}
    for name, into in (('README', readme), ('CHANGELOG', changelog)):
        for path in sorted(folder.glob(f'{name}*.md')):
            language = path.stem.split('.', 1)[1] if '.' in path.stem else 'en'
            into[language] = path.read_text(encoding='utf-8')[:64 * 1024]
    return Entry(raw, translations, readme, 'folder', 'test', folder=folder, changelog=changelog,
                 image=STORE_IMAGE if (folder / STORE_IMAGE).is_file() else None)



