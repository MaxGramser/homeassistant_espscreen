"""What there is: the index, the folders someone makes a plugin in, the ones added with a link, and the release a screen
runs (docs/PLUGINS.md)."""
import json
import logging
import time
from pathlib import Path

import core
import plugin_manifest as pm
import yaml
from i18n import t
from plugins.github import GITHUB_API, GitHubLink, NotThere, TESSERA_OWNER
from plugins.known import (Entry, FOLDER, GITHUB_LINK, INDEX_TTL, origin_of, read_folder, read_whole)
from plugins.likes import LIKES_MAX

LOG = logging.getLogger('plugins')

INDEX_URL = 'https://raw.githubusercontent.com/MaxGramser/tessera-plugins/{branch}/index.json'

# How often a plugin added with a link asks its repository for a newer release: two calls of GitHub's API each time,
# which allows 60 an hour to an app without a token.
LINK_TTL = 60 * 60
INDEX_MAX = 2 * 1024 * 1024
INDEX_FORMAT = 1
PICTURES_REST = 60            # seconds without a question for a picture, once GitHub could not be reached (read_bytes)
GITHUB_REPOSITORY = 'https://api.github.com/repositories/{id}'
REMOVED = '.removed'          # tessera-plugins/.removed/: folders taken off the Plugins page (forget_folder)


class Shelf:
    def _index_file(self):
        return self.data / 'index.json'

    def _load_cached_index(self):
        try:
            cached = json.loads(self._index_file().read_text())
        except (OSError, ValueError):
            return
        self._take_index(cached.get('index') or {}, cached.get('etag'), cached.get('at'))
        self.index_state['branch'] = cached.get('branch')

    def _take_index(self, index, etag=None, at=None):
        if not isinstance(index, dict) or index.get('format') != INDEX_FORMAT:
            self.index_state['error'] = 'format'
            return
        entries = {}
        for item in index.get('plugins') or []:
            try:
                repo = str(item.get('repo') or '')
                label = 'tessera' if item.get('label') == 'tessera' and repo.lower().startswith(TESSERA_OWNER.lower()) else 'community'
                release = item.get('release') or {}
                entry = Entry(item['manifest'], item.get('translations') or {}, item.get('readme') or {}, 'index', label,
                              repo=repo, path=item.get('path') or '.', ref=release.get('sha'), status=item.get('status', 'ok'),
                              repo_id=item.get('repo_id'), date=release.get('date'),
                              changelog=item.get('changelog') if isinstance(item.get('changelog'), dict) else None,
                              image=item.get('image'))
            except (pm.ManifestError, KeyError, TypeError, ValueError) as error:
                LOG.warning('Index plugin %s skipped: %s', (item or {}).get('id') if isinstance(item, dict) else '?', error)
                continue
            entries[entry.id] = entry
        self.index = entries
        blocked = [b for b in index.get('blocked') or [] if isinstance(b, dict)]
        newly = blocked != self.index_state['blocked']
        self.index_state.update(at=at, etag=etag, error=None, blocked=blocked,
                                featured=[i for i in index.get('featured') or [] if isinstance(i, str) and i in entries])
        self._know_tiles()
        if newly:
            self.drop_blocked()

    @staticmethod
    def index_branches():
        """The branches of the plugins repository whose index.json this app reads, the first that has one. The plugins
        repository has a dev branch as Tessera has (its AGENTS.md, "Branches"): a plugin that needs what only Tessera's
        dev firmware has waits there for Tessera's next release. The dev app reads it, so such a plugin is installed and
        updated the way every plugin is; it falls back on main while dev has no index. Every other app reads main."""
        return ('dev', 'main') if core.channel() == 'dev' else ('main',)

    async def refresh_index(self, force=False):
        """index.json again when it is older than INDEX_TTL (or `force`), with its ETag; the last one stays offline."""
        if not force and time.monotonic() - self.index_state['checked'] < INDEX_TTL and self.index_state['at']:
            return
        self.index_state['checked'] = time.monotonic()
        import aiohttp
        try:
            if self.http is None or self.http.closed:
                self.http = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=15),
                                                  headers={'User-Agent': self.fetcher.user_agent})
            index = None
            for branch in self.index_branches():
                same = self.index_state.get('branch') == branch
                headers = {'If-None-Match': self.index_state['etag']} if self.index_state['etag'] and same and not force else {}
                async with self.http.get(INDEX_URL.format(branch=branch), headers=headers) as response:
                    if response.status == 304:
                        return
                    if response.status == 404 and branch != self.index_branches()[-1]:
                        continue
                    response.raise_for_status()
                    index = json.loads(await read_whole(response, INDEX_MAX))
                    etag = response.headers.get('ETag')
                    self.index_state['branch'] = branch
                    break
        except Exception as error:
            self.index_state['error'] = type(error).__name__
            LOG.info('Plugin index not read (%s)', error)
            return
        at = time.time()
        self._take_index(index, etag, at)
        try:
            self.data.mkdir(parents=True, exist_ok=True)
            self._index_file().write_text(json.dumps({'index': index, 'etag': etag, 'at': at,
                                                      'branch': self.index_state['branch']}))
        except OSError as error:
            LOG.warning('Plugin index not kept (%s)', error)

    def folder_root(self):
        return self.config.parent / FOLDER

    def scan_folders(self):
        """The plugins someone is making, in tessera-plugins/<id>/ beside the ESPHome folder."""
        found, errors = {}, {}
        root = self.folder_root()
        if root.is_dir():
            for folder in sorted(root.iterdir()):
                if not (folder / 'tessera-plugin.yaml').is_file() or folder.is_symlink():
                    continue
                try:
                    entry = read_folder(folder)
                except (OSError, ValueError, yaml.YAMLError, pm.ManifestError) as error:
                    errors[folder.name] = str(error)[:300]
                    continue
                if entry.id != folder.name:
                    errors[folder.name] = f'the folder must be called {entry.id}, as the plugin\'s id'
                    continue
                found[entry.id] = entry
        self.folders, self.folder_errors = found, errors
        self._know_tiles()

    def _snapshot_file(self, plugin, ref):
        return self.data / 'releases' / f'{plugin}-{ref}.json'

    def snapshot_of(self, plugin, ref):
        """The manifest, texts and README of an installed release, kept when it was installed: an older version stays
        known after the index moved on."""
        key = (plugin, ref)
        if key not in self.snapshots:
            try:
                data = json.loads(self._snapshot_file(plugin, ref).read_text())
                self.snapshots[key] = Entry(data['raw'], data['translations'], data.get('readme') or {}, data['source'],
                                            data['label'], repo=data.get('repo'), path=data.get('path'), ref=data.get('ref'),
                                            repo_id=data.get('repo_id'), branch=data.get('branch'), date=data.get('date'),
                                            changelog=data.get('changelog'), image=data.get('image'))
            except (OSError, ValueError, KeyError, pm.ManifestError):
                return None
        return self.snapshots[key]

    def keep_snapshot(self, entry):
        path = self._snapshot_file(entry.id, entry.ref)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(entry.snapshot()))
        self.snapshots[(entry.id, entry.ref)] = entry

    def entry_for(self, record):
        """What an installed plugin is: its folder, the branch it follows, or the release it is pinned to."""
        if record.get('source') == 'folder':
            return self.folders.get(record['id'])
        # Pinned to the commit it was built from, as every source but a folder: its snapshot, or the link or index entry
        # of that same commit. A release just read from a link has no snapshot until apply() has written the plugins
        # file, and is in no index, so the link stands in (#260).
        ref = record.get('ref')
        found = self.snapshot_of(record['id'], ref)
        if not found and record.get('source') in ('link', 'branch'):
            link = self.links.get(record['id'])
            found = link if link and link.ref == ref else None
        if not found and record.get('source') != 'branch':
            index = self.index.get(record['id'])
            found = index if index and index.ref == ref else None
        return found

    def secret_values(self, entry, inbox=None):
        """The secrets a fetch of this plugin may carry: filled in for its own origin (a folder someone is making in
        their own config folder may use any), for this screen where one is set for it."""
        return self.secrets.of(entry.id, inbox, None if entry.source == 'folder' else entry.origin)

    def known(self, plugin, inbox=None):
        """The manifest of this plugin: the one this screen runs when `inbox` is given, else any on a screen, then a
        folder, then the index. Two screens may run two plugins of one id (a fork, a folder being made); a tile asks with
        its screen, so it gets its own plugin's fetch, options and secrets."""
        record = self.store.get(inbox, plugin) if inbox else None
        entry = self.entry_for(record) if record else None
        if entry:
            return entry
        for records in self.store.everywhere().values():
            for record in records:
                if record['id'] == plugin:
                    entry = self.entry_for(record)
                    if entry:
                        return entry
        return self.folders.get(plugin) or self.links.get(plugin) or self.index.get(plugin)

    def _know_tiles(self):
        """Every tile type's price for core.tile_cost (the screen's plugin_host::bytes uses the same manifest)."""
        prices = {}
        for entry in [*self.index.values(), *self.folders.values(), *self.snapshots.values(), *self.links.values()]:
            for tile in entry.manifest['tiles']:
                prices[f'plugin:{entry.id}.{tile["id"]}'] = tile['memory']
        core.PLUGIN_MEMORY.clear()
        core.PLUGIN_MEMORY.update(prices)

    def blocked(self, entry):
        for item in self.index_state['blocked']:
            if item.get('plugin') == entry.id and (entry.version in (item.get('versions') or []) or
                                                   (entry.ref and entry.ref == item.get('sha'))):
                return str(item.get('reason') or 'blocked')
        return None

    def blocked_record(self, record):
        """Why the plugin a screen runs is blocked, or None."""
        for item in self.index_state['blocked']:
            if item.get('plugin') == record.get('id') and (record.get('version') in (item.get('versions') or []) or
                                                           (record.get('ref') and record.get('ref') == item.get('sha'))):
                return str(item.get('reason') or 'blocked')
        return None

    def drop_blocked(self):
        """A release the index blocks leaves the firmware of every screen that runs it at that screen's next build: its
        plugins file is written again without it, whatever starts the build (an update, ESPHome's Device Builder). The
        editor says why and offers the newer release."""
        if not self.ready:
            return
        for inbox, records in self.store.everywhere().items():
            if any(self.blocked_record(record) for record in records):
                LOG.warning('A plugin on screen %s is blocked: it leaves the next build', inbox)
                self.rewrite_sidecar(inbox)

    def rewrite_sidecar(self, inbox):
        """Write a screen's plugins file again from its records, without building."""
        try:
            screen = self.manager.screen(inbox)
            profile = self.manager.updates.resolve(screen)[0] if screen else None
            if profile:
                self.manager.firmware.save_plugins(profile, self.sidecar(inbox))
        except Exception as error:   # the next apply writes it anyway
            LOG.warning('Plugins file of %s not written again: %s', inbox, error)

    async def _read_repository_file(self, url, kept, limit=LIKES_MAX):
        """A JSON file of the plugins repository (likes.json, stats.json, a list of modules) with its ETag: the data, or
        None when it did not change or could not be read."""
        import aiohttp
        try:
            if self.http is None or self.http.closed:
                self.http = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=15),
                                                  headers={'User-Agent': self.fetcher.user_agent})
            headers = {'If-None-Match': kept['etag']} if kept['etag'] else {}
            async with self.http.get(url, headers=headers) as response:
                if response.status == 304:
                    return None
                response.raise_for_status()
                data = json.loads(await read_whole(response, limit))
                kept['etag'] = response.headers.get('ETag')
                return data
        except Exception as error:
            LOG.info('Plugin %s not read (%s)', url.rsplit('/', 1)[-1], error)
            return None

    async def resolve_link(self, url, branch=None, folder=None, path=None):
        """A plugin from a link, read before anything is built (plugins/github.py), or from a folder in tessera-plugins/.
        The editor then shows its details like any plugin's. `path`: the plugin's folder in the repository, for a link
        without one (refresh_links)."""
        if folder:
            self.scan_folders()
            name = Path(str(folder).rstrip('/')).name
            if name in self.folder_errors:
                raise ValueError(t('addon.errors.plugins.folder', folder=name, why=self.folder_errors[name]))
            if name not in self.folders:
                raise ValueError(t('addon.errors.plugins.link_not_found'))
            return self.folders[name]
        entry = await GitHubLink(self._github, url, branch, path).entry()
        self.links[entry.id] = entry
        self._know_tiles()
        return entry

    def forget_link(self, plugin):
        """Take a plugin someone added with a link (a release or a branch) off the Plugins page again. Only one that
        runs on no screen: one a screen runs is taken off the screen first, which is what keeps its commit pinned."""
        if plugin not in self.links:
            raise ValueError(t('addon.errors.plugins.unknown', id=plugin))
        if any(record['id'] == plugin for records in self.store.everywhere().values() for record in records):
            raise ValueError(t('addon.errors.plugins.forget_running'))
        del self.links[plugin]
        self._know_tiles()

    def forget_folder(self, plugin):
        """Take a plugin someone was making in tessera-plugins/<id>/ off the Plugins page. Only one no screen runs from
        its folder (a screen that does is taken off first, or its next build would miss the folder). The folder is not
        deleted but moved to tessera-plugins/.removed/<id>, which the scan skips: the person's own work, maybe not kept
        anywhere else, is theirs to delete. Returns the new place."""
        self.scan_folders()
        entry = self.folders.get(plugin)
        if entry is None:
            raise ValueError(t('addon.errors.plugins.unknown', id=plugin))
        if any(record['id'] == plugin and record.get('source') == 'folder'
               for records in self.store.everywhere().values() for record in records):
            raise ValueError(t('addon.errors.plugins.forget_running'))
        root = self.folder_root()
        folder = Path(entry.folder)
        if folder.parent != root or folder.is_symlink() or not folder.is_dir():
            raise ValueError(t('addon.errors.plugins.unknown', id=plugin))
        aside = root / REMOVED
        aside.mkdir(exist_ok=True)
        target, n = aside / folder.name, 2
        while target.exists():
            target, n = aside / f'{folder.name}-{n}', n + 1
        folder.rename(target)
        self.scan_folders()
        return target

    async def refresh_links(self, force=False):
        """A plugin added with a link follows its repository: its newest release (a link) or the newest commit of its
        branch (a test) is asked for at most every LINK_TTL, and the editor offers it as an update. The repository is
        found again by its number, so a rename is followed and a new repository that took the old name is never built.
        Nothing goes through Tessera: the maker publishes, the app sees it."""
        if not force and time.monotonic() - self.links_checked < LINK_TTL:
            return
        self.links_checked = time.monotonic()
        seen = set()
        for inbox, records in self.store.everywhere().items():
            for record in records:
                if record.get('source') not in ('link', 'branch'):
                    continue
                entry = self.entry_for(record) or self.links.get(record['id'])
                if not entry or not entry.repo or not GITHUB_LINK.match(entry.repo):
                    continue
                try:
                    repo = entry.repo
                    if entry.repo_id:
                        info = await self._github(GITHUB_REPOSITORY.format(id=int(entry.repo_id)))
                        moved = f'https://github.com/{info["full_name"]}'
                        if GITHUB_LINK.match(moved) and origin_of(moved) != origin_of(repo):
                            LOG.info('Plugin %s: its repository is now %s', record['id'], moved)
                            repo = moved
                            self.store.put(inbox, {**record, 'repo': moved})
                            self.rewrite_sidecar(inbox)
                    branch = record.get('branch')
                    key = (record['id'], origin_of(repo, entry.path), branch)
                    if key in seen:
                        continue
                    seen.add(key)
                    owner, name = GITHUB_LINK.match(repo).groups()[:2]
                    api = GITHUB_API.format(owner=owner, repo=name)
                    if record.get('source') == 'branch' and branch:
                        newest = (await self._github(f'{api}/commits/{branch}'))['sha']
                    else:
                        tag = (await self._github(f'{api}/releases/latest'))['tag_name']
                        newest = (await self._github(f'{api}/commits/{tag}'))['sha']
                    if newest != entry.ref or entry.repo != repo:
                        await self.resolve_link(repo, branch=branch if record.get('source') == 'branch' else None,
                                                path=entry.path)   # newer: read it whole
                    else:
                        self.links[record['id']] = entry   # the one installed is the newest
                except Exception as error:   # offline, rate-limited, a release that no longer reads: keep what is there
                    LOG.info('Plugin %s: newest release not read (%s)', record['id'], error)

    async def read_bytes(self, url, limit):
        """A picture from GitHub, at most `limit` bytes; None when there is none or it could not be read. A store asks for
        dozens at once: with GitHub out of reach it asks nothing for PICTURES_REST seconds, so nobody waits for each."""
        import aiohttp
        if time.monotonic() < self.pictures_rest:
            return None
        try:
            if self.http is None or self.http.closed:
                self.http = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=15),
                                                  headers={'User-Agent': self.fetcher.user_agent})
            async with self.http.get(url) as response:
                return await read_whole(response, limit) if response.status == 200 else None
        except (aiohttp.ClientError, TimeoutError, ValueError) as error:
            if isinstance(error, (aiohttp.ClientConnectionError, TimeoutError)):
                self.pictures_rest = time.monotonic() + PICTURES_REST
            LOG.info('%s not read (%s)', url.rsplit('/', 1)[-1], error)
            return None

    async def _github(self, url, text=False):
        import aiohttp
        if self.http is None or self.http.closed:
            self.http = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=15),
                                              headers={'User-Agent': self.fetcher.user_agent})
        async with self.http.get(url, headers={'Accept': 'application/vnd.github+json'}) as response:
            if response.status in (404, 422):   # 422: a commit asked by a branch that is not there
                raise NotThere(t('addon.errors.plugins.link_not_found'))
            if response.status in (403, 429):
                raise ValueError(t('addon.errors.plugins.link_rate'))
            response.raise_for_status()
            try:
                raw = await read_whole(response, INDEX_MAX)
            except ValueError:
                raise ValueError(t('addon.errors.plugins.link_not_found')) from None
            return raw.decode('utf-8', errors='replace') if text else json.loads(raw)

    def running(self):
        """What each screen's last hello said it runs: {inbox: [{id, version, tiles}]}."""
        out = {}
        for inbox, sender in getattr(self.manager, 'page_senders', {}).items():
            if getattr(sender, 'plugin_api', None):
                out[inbox] = list(getattr(sender, 'plugins', []))
        return out

    def listed(self):
        """One plugin per id, as the editor lists them: the index's, a link someone added in this app over it, and a folder
        someone is making over both."""
        listed = {}
        for entry in [*self.index.values(), *self.links.values(), *self.folders.values()]:
            listed[entry.id] = entry
        return listed
