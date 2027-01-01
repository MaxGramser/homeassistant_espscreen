"""What a person asks of a screen's plugins: what adding and removing comes to, and doing it."""
import time

import plugin_defaults
import plugin_manifest as pm
from i18n import t
from plugins.addition import Addition
from plugins.known import record_origin
from plugins.plan import feature_name, Plan


class Changes:
    def entry_asked(self, item):
        if not isinstance(item, dict) or not isinstance(item.get('id'), str):
            raise ValueError(t('addon.errors.plugins.request'))
        source = item.get('source') or ('folder' if item['id'] in self.folders else 'index')
        entry = (self.folders if source == 'folder' else self.links if source in ('link', 'branch') else self.index).get(item['id'])
        if entry is None:
            raise ValueError(t('addon.errors.plugins.unknown', id=item['id']))
        return entry

    def plan(self, inbox, body, language='en'):
        """What adding and removing these plugins on one screen comes to, for the editor to show before anything is built:
        what comes along and why, a feature to choose a plugin for, what else could go, and why it cannot be done."""
        screen = self.screen_of(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        if not isinstance(body, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        self.scan_folders()
        plan = Plan(self, screen, body, language).made()
        if plan.get('error'):
            return {'error': plan['error'], 'needed_by': plan.get('needed_by') or {}}
        return {'error': None,
                'add': [{'id': step['entry'].id, 'source': step['entry'].source, 'auto': step['auto'], 'for': step['for'],
                         'flash_kb': step['entry'].manifest['flash_kb'],
                         'permission_hash': pm.permission_hash(step['entry'].manifest)} for step in plan['add']],
                'remove': plan['remove'], 'choose': plan['choose'], 'orphans': plan['orphans']}

    async def apply(self, inbox, body, queue=True):
        """Add and remove plugins on one screen, write its plugins file and build it (`queue` False: written and not
        built, for a build that is about to run anyway, join_accepted). `body`:
        {"add": [{"id", "source": "index"|"folder"|"link"|"branch", "parts": [...], "values": {...}, "secrets": {...},
        "consent": bool, "switch": bool, "auto": bool}], "remove": [id], "providers": {feature: id}}. What the plugins
        asked for need comes along in the same build (plugins/plan.py), marked as come along; `switch` replaces a plugin
        of the same id from another origin on this screen, which nothing does unasked."""
        if not isinstance(body, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        screen = self.screen_of(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        inbox = screen['id']
        profile, host = self.manager.updates.resolve(screen)
        self.scan_folders()
        plan = self._possible(Plan(self, screen, body).made())
        # A screen the app has a profile for but no address of cannot be built now: say so before anything changes, so the
        # person tries again once it is on (the editor keeps what was set aside).
        if profile and not host:
            raise ValueError(t('addon.errors.plugins.offline', screen=screen.get('name') or screen.get('node') or inbox))
        # Everything is checked first and nothing is kept until the plugins file is written: a request that is refused
        # halfway, or a file the app cannot write, leaves the records, the secrets and the file as they were.
        given = {item['id']: item for item in body.get('add') or [] if isinstance(item, dict)}
        added = [Addition(step, given.get(step['entry'].id) or {}, self.store.get(inbox, step['entry'].id), bool(profile))
                 for step in plan['add']]
        before = self.store.of(inbox)
        replaced = {*plan['remove'], *(addition.entry.id for addition in added)}
        text = self.sidecar(inbox, [record for record in before if record['id'] not in replaced]
                            + [dict(addition.record, changed=int(time.time())) for addition in added])
        if profile:
            self.manager.firmware.save_plugins(profile, text)
        self._keep(inbox, added)
        for plugin in plan['remove']:
            self._drop(inbox, plugin)
        self._know_tiles()
        if not profile:
            # A screen built from its own YAML: the app cannot build it, so the page shows the file and the line.
            name = screen.get('node') or 'screen'
            return {'own_yaml': True, 'file': f'{name}.plugins.yaml', 'content': text, 'line': self.attach_line(f'{name}.yaml')}
        # A plugin whose parts changed builds from an empty build folder (BuildQueue, Build.fresh).
        parts = {record['id']: sorted(record.get('parts') or []) for record in before}
        fresh = any(parts.get(addition.entry.id, sorted(addition.record['parts'])) != sorted(addition.record['parts'])
                    for addition in added)
        if not queue:
            return {'written': True, 'built': False, 'fresh': fresh}
        # The screen's build waits its turn in the app's one build line (build_queue, docs/BUILDS.md): ticking three
        # screens on the Plugins page builds them one after the other. A screen asked again while its build waits builds
        # once, with everything asked for it, and so does one whose update waits; one asked while its build runs builds
        # once more after it, since that build may have read its YAML before this change.
        build = self._queue(inbox, profile, host, add=[addition.entry.id for addition in added], remove=plan['remove'], fresh=fresh)
        return {'written': True, 'built': True, 'queued': self.manager.build_queue.place(build)}

    def _possible(self, plan):
        """The plan, or ValueError: it cannot be done, or the person has a plugin to choose first."""
        if plan.get('error'):
            raise ValueError(plan['error'])
        if plan['choose']:
            first, listed = plan['choose'][0], self.listed()
            raise ValueError(t('addon.errors.plugins.choose', feature=feature_name(first['feature']),
                               name=listed[first['for']].text('name') if first['for'] in listed else first['for']))
        return plan

    def _keep(self, inbox, added):
        """The plugins file is written: now the records and the secrets follow."""
        for addition in added:
            if addition.entry.source in ('index', 'link', 'branch'):
                self.keep_snapshot(addition.entry)
            self.store.put(inbox, addition.record)
        for addition in added:
            for name, value, for_all in addition.secrets:
                self.secrets.set(addition.entry.id, name, value, 'all' if for_all else inbox, addition.secret_origin)

    def _drop(self, inbox, plugin):
        gone = self.store.get(inbox, plugin)
        self.store.remove(inbox, plugin)
        # Taken off by a person: the app does not suggest it for this screen again.
        if plugin in plugin_defaults.suggested_ids():
            self.store.answer(inbox, plugin, False)
        origin = record_origin(gone) if gone else None
        # The last screen that ran it takes its secrets along.
        if gone and not any(record_origin(record) == origin for records in self.store.everywhere().values()
                            for record in records if record['id'] == plugin):
            self.secrets.drop_plugin(plugin, None if origin == 'folder' else origin)
        self.secrets.drop_scope(plugin, inbox)
        self.tidy_drawn()

    def _queue(self, inbox, profile, host, add, remove=(), fresh=False):
        """A plugin build of a screen in the build line, settled by `_built` once it ends (the one way every plugin build is
        asked for: a change, a build a restart cut off, the version before). Joins a build of the screen that waits."""
        build = self.manager.build_queue.add('plugins', profile, self._build, screen=inbox, target=host,
                                             plugins={'add': list(add), 'remove': list(remove), 'fresh': fresh})
        if self._built not in build.ends:
            build.ends.append(self._built)
        notify = getattr(self.manager, 'notify', None)
        if notify:
            notify()
        return build

    def updates_on(self, inbox):
        """The plugins of a screen with a newer release in the index than it runs, from the same origin:
        [(plugin, version, name)] (update_notice.py; the editor works it out the same way, plugins.hasUpdate)."""
        out = []
        for record in self.store.of(inbox):
            if record.get('state', 'active') != 'active' or record.get('source', 'index') != 'index':
                continue
            offer = self.index.get(record['id'])
            if offer and offer.version != record.get('version') and offer.origin == record_origin(record):
                out.append((record['id'], offer.version, offer.text('name')))
        return out

    # ---- Back to the version before (one tap in the editor) ----
    def go_back(self, inbox, plugin):
        """Build a screen again with the version of a plugin it ran before the last update (`before`, its files kept as
        its snapshot): for a version that does not run well on it. Like an update, a build that fails keeps what runs."""
        screen = self.screen_of(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        inbox = screen['id']
        record = self.store.get(inbox, plugin)
        before = (record or {}).get('before')
        if not record or not before or not self.snapshot_of(plugin, before.get('ref')) and before.get('source') != 'folder':
            raise ValueError(t('addon.errors.plugins.no_before'))
        profile, host = self.manager.updates.resolve(screen)
        if not profile or not host:
            raise ValueError(t('addon.errors.plugins.offline', screen=screen.get('name') or inbox))
        now = {k: v for k, v in record.items() if k not in ('before', 'previous', 'failed_update', 'verified')}
        fresh = sorted(before.get('parts') or []) != sorted(now.get('parts') or [])
        self.store.put(inbox, dict(before, state='building', previous=now, changed=int(time.time())))
        self.manager.firmware.save_plugins(profile, self.sidecar(inbox))
        build = self._queue(inbox, profile, host, add=[plugin], fresh=fresh)
        return {'written': True, 'built': True, 'queued': self.manager.build_queue.place(build)}

    # ---- Everything for one screen in one build ----
    async def update_everything(self, inbox, body):
        """A screen's firmware update and its plugin updates in one build: the plugins file is written with the new
        versions, and the firmware update builds it (an update builds the screen's plugins file too), settling the
        plugins as a plugin build would. Without a firmware update it is a plugin build."""
        screen = self.screen_of(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        inbox = screen['id']
        updates = self.manager.updates
        firmware = updates.state_for(screen).get('available') and screen.get('online') and not updates.build_of(inbox)
        if not firmware:
            return await self.apply(inbox, body) if (body or {}).get('add') else updates.start(inbox)
        result = await self.apply(inbox, body, queue=False) if (body or {}).get('add') else {}
        building = [r['id'] for r in self.store.of(inbox) if r.get('state') == 'building']
        updates.start(inbox)
        build = updates.build_of(inbox)
        if build is not None and building:
            build.plugins['add'] = sorted(set(build.plugins['add']) | set(building))
            # A plugin whose parts changed builds from an empty build folder: before its steps start (the build line
            # starts them in a task of their own).
            build.fresh = build.fresh or bool(result.get('fresh'))
            if self._built not in build.ends:
                build.ends.append(self._built)
        self.manager.notify()
        return {**{k: v for k, v in result.items() if k != 'fresh'}, 'built': True, 'firmware': True}
