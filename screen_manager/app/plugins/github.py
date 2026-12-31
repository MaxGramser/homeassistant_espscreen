"""A plugin from a link to GitHub, read before anything is built: the newest release of the repository, or a branch to
test, pinned to the commit it was read at (what is built is what the editor showed; a newer commit is an update).
Shelf.resolve_link keeps it. tests/test_plugins.py."""
import json
import re

import plugin_manifest as pm
import yaml
from i18n import t
from plugins.known import Entry, GITHUB_LINK, GITHUB_RAW, STORE_IMAGE, STORE_IMAGE_MAX

TESSERA_OWNER = 'https://github.com/MaxGramser/'
GITHUB_API = 'https://api.github.com/repos/{owner}/{repo}'
BRANCH = re.compile(r'[A-Za-z0-9_./-]{1,100}')
# The folder goes into the screen's plugins file and into git's path: letters, digits, . _ - and /, never a step up or a
# character YAML or a shell reads as something else.
FOLDER_PATH = re.compile(r'[A-Za-z0-9_.-]+(/[A-Za-z0-9_.-]+)*')
FULL_NAME = re.compile(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+')
TEXT_FILE = re.compile(r'(README|CHANGELOG)(?:\.([a-z]{2}(?:-[A-Za-z]{2})?))?\.md')
TEXT_BYTES = 64 * 1024
LANGUAGES_MAX = 16


class NotThere(ValueError):
    """GitHub has nothing at that address: no such repository, release or file."""


class GitHubLink:
    """`ask(url, text=False)`: a question to GitHub, its JSON or its text (Shelf._github). `path`: the plugin's folder in
    the repository, for a link without one."""

    def __init__(self, ask, url, branch=None, path=None):
        self.ask = ask
        match = GITHUB_LINK.match(str(url or '').strip())
        if not match:
            raise ValueError(t('addon.errors.plugins.link_invalid'))
        self.owner, self.repo, self.tree_ref, path_in_link = match.groups()
        self.path = (path or path_in_link or '.').strip('/') or '.'
        self.branch = (branch or '').strip() or None
        self.repo_id = self.default_branch = self.sha = None
        if self.path != '.' and (not FOLDER_PATH.fullmatch(self.path) or '..' in self.path.split('/')) \
                or self.branch and not BRANCH.fullmatch(self.branch):
            raise ValueError(t('addon.errors.plugins.link_invalid'))

    @property
    def api(self):
        return GITHUB_API.format(owner=self.owner, repo=self.repo)

    @property
    def base(self):
        return '' if self.path == '.' else self.path + '/'

    async def entry(self):
        await self.read_repository()
        await self.find_commit()
        manifest = yaml.safe_load(await self.file('tessera-plugin.yaml'))
        translations = await self.translations()
        texts, image = await self.pages()
        repo_url = f'https://github.com/{self.owner}/{self.repo}'
        label = 'test' if self.branch else ('tessera' if repo_url.lower().startswith(TESSERA_OWNER.lower()) else 'community')
        try:
            return Entry(manifest, translations, texts['README'], 'branch' if self.branch else 'link', label, repo=repo_url,
                         path=self.path, ref=self.sha, repo_id=self.repo_id, branch=self.branch, changelog=texts['CHANGELOG'],
                         image=image)
        except pm.ManifestError as error:
            raise ValueError(t('addon.errors.plugins.manifest', why=str(error)[:200]))

    async def read_repository(self):
        """The repository as GitHub knows it now: its number, which follows a rename and differs for a new repository that
        took an old name, and its name as GitHub writes it (a link to a renamed repository still finds it)."""
        info = await self.ask(self.api)
        if not isinstance(info, dict):
            return
        self.repo_id = info.get('id') if isinstance(info.get('id'), int) else None
        self.default_branch = info.get('default_branch')
        full_name = str(info.get('full_name') or '')
        if FULL_NAME.fullmatch(full_name):
            self.owner, self.repo = full_name.split('/')

    async def find_commit(self):
        """What is built: the branch asked for, else the newest release, which refresh_links follows, also for a link
        copied from GitHub (.../tree/main/<folder>), which names the plugin's folder. A repository without a release: the
        simplest way to try a plugin is to push it. The link's branch, else the repository's default branch, becomes a
        test pinned to its newest commit; a newer push is offered as an update."""
        if not self.branch:
            try:
                self.sha = await self.commit((await self.ask(f'{self.api}/releases/latest'))['tag_name'])
                return
            except ValueError:
                self.branch = self.tree_ref or self.default_branch
                if not self.branch or not BRANCH.fullmatch(self.branch):
                    raise
        try:
            self.sha = await self.commit(self.branch)
        except NotThere:
            raise ValueError(t('addon.errors.plugins.link_no_branch', branch=self.branch)) from None

    async def commit(self, ref):
        return (await self.ask(f'{self.api}/commits/{ref}'))['sha']

    async def file(self, name):
        return await self.ask(GITHUB_RAW.format(owner=self.owner, repo=self.repo, ref=self.sha, path=self.base + name), text=True)

    async def listing(self, folder):
        files = await self.ask(f'{self.api}/contents/{folder}?ref={self.sha}')
        return files if isinstance(files, list) else []

    async def translations(self):
        found = {}
        for item in await self.listing(f'{self.base}translations'):
            name = item.get('name', '')
            if name.endswith('.json') and len(found) < LANGUAGES_MAX:
                try:
                    found[name[:-5]] = json.loads(await self.file('translations/' + name))
                except ValueError:
                    continue
        return found

    async def pages(self):
        """({'README': {language: text}, 'CHANGELOG': ...}, the store's picture or None) of the plugin's folder."""
        texts, image = {'README': {}, 'CHANGELOG': {}}, None
        for item in await self.listing('' if self.path == '.' else self.path):
            name = item.get('name', '')
            if name == STORE_IMAGE and isinstance(item.get('size'), int) and item['size'] <= STORE_IMAGE_MAX:
                image = STORE_IMAGE
            found = TEXT_FILE.fullmatch(name)
            if found:
                texts[found.group(1)][found.group(2) or 'en'] = (await self.file(name))[:TEXT_BYTES]
        return texts, image
