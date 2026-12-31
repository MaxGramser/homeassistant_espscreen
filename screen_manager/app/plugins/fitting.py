"""Whether a plugin fits a screen, and which ones suit the hardware its board has (plugin_defaults.py)."""
import logging
import time

import build_cache
import core
import plugin_defaults
import plugin_manifest as pm
from build_failures import build_reason
from i18n import t
from plugins.known import Entry, version_tuple

LOG = logging.getLogger('plugins')


class Fitting:
    def features_on(self, screen, records=None):
        """The features a screen has: what its board brings (boards.json `features`) and what its plugins bring."""
        have = set(core.SHAPES.get(core.board_of(screen), {}).get('features') or [])
        for record in self.store.of(screen['id']) if records is None else records:
            entry = self.entry_for(record)
            if entry and not self.blocked_record(record):
                have |= set(entry.manifest['provides'])
        return have

    def fits(self, entry, screen, deep=True):
        """None when the plugin fits this screen, else the reason (the editor's Misfit words). `deep`: also what it
        needs, one step down: a plugin it needs that the screen lacks must exist and fit, and every feature it needs must
        be on the screen or brought by a plugin that fits."""
        manifest = entry.manifest
        if not pm.api_fits(manifest['api']):
            return 'api'
        if manifest['boards'] != 'any' and core.board_of(screen) not in manifest['boards']:
            return 'board'
        # What the board brings itself (boards.json `features`): a plugin that brings it too would define its id twice.
        # A screen that had such a plugin before its board brought the feature leaves it out of its build (sidecar).
        if set(manifest['provides']) & set(core.SHAPES.get(core.board_of(screen), {}).get('features') or []):
            return 'built_in'
        # The same for a setting: a board with a Tap sound of its own needs no plugin for it, which would tick a second
        # time and give the screen two switches of one name, and ESPHome builds no screen with those.
        if {s['key'] for s in manifest['settings']} & set(core.SHAPES.get(core.board_of(screen), {}).get('catalog', {}).get('settings') or []):
            return 'built_in'
        # PSRAM: a board that draws camera pictures has it (features/camera.yaml is for PSRAM boards only).
        if manifest['requires']['psram'] and not screen.get('pictures') and not core.SHAPES.get(core.board_of(screen), {}).get('camera'):
            return 'psram'
        if self.blocked(entry):
            return 'blocked'
        # The ESPHome the app builds with (its Dockerfile); a screen with its own YAML may build with another.
        wanted, have = manifest['requires'].get('esphome'), build_cache.esphome_version()
        if wanted and have and version_tuple(have) < version_tuple(wanted):
            return 'esphome'
        if deep and (manifest['requires']['plugins'] or manifest['requires']['features']):
            for need in manifest['requires']['plugins']:
                other = self.index.get(need) or self.folders.get(need)
                if not self.store.get(screen['id'], need) and (other is None or self.fits(other, screen, deep=False)):
                    return 'needs'
            have = self.features_on(screen)
            for feature in manifest['requires']['features']:
                if feature not in have and not self.providers(feature, screen):
                    return 'feature'
        return None

    def _shown(self, entry):
        # Its texts in every language it has, as the stars card gives them: the editor picks.
        words = lambda key: dict(entry.texts.get(key) or {'en': key})
        return {'id': entry.id, 'name': words('name'), 'summary': words('summary'), 'version': entry.version,
                'image': self.image_url(entry)}

    def _suggestion(self, rule, entry):
        return {**self._shown(entry), 'why': rule['why']}

    def _listed_for(self, board, ids):
        """{id: entry} of those of these plugins the index offers and that fit a new screen of this board."""
        if not self.ready or not core.plugins_enabled():
            return {}
        found = ((plugin, self.index.get(plugin)) for plugin in ids)
        return {plugin: entry for plugin, entry in found if entry and not self.fits(entry, {'id': None, 'board': board})}

    def shown_for_board(self, board, ids):
        """New screen's words for the plugins an edition of a board's prebuilt firmware adds (docs/PREBUILT.md), or None
        when this app could not keep one of them on the screen: then its next build would take that plugin off again."""
        found = self._listed_for(board, ids)
        return [self._shown(found[plugin]) for plugin in ids] if set(found) == set(ids) else None

    def _suggested(self, screen):
        """[(rule, entry)]: the rules this screen's board meets whose plugin the index offers, at a version worth
        suggesting, and that fits the screen. `screen` may be one that is still being made: {'id': None, 'board': key}."""
        if not self.ready or not core.plugins_enabled():
            return []
        found = []
        for rule in plugin_defaults.rules_for(core.SHAPES.get(core.board_of(screen), {}).get('features')):
            entry = self.index.get(rule['plugin'])
            if entry is None or version_tuple(entry.version) < rule['since'] or self.fits(entry, screen):
                continue
            found.append((rule, entry))
        return found

    def suggest_for_board(self, board):
        """New screen's Plugins step: what this board's rules suggest, each with the key of its reason."""
        return [self._suggestion(rule, entry) for rule, entry in self._suggested({'id': None, 'board': board})]

    def suggested(self, screen):
        """[(rule, entry)] for a screen that is there: as _suggested, and not on the screen (a plugin that failed to
        build stays listed there), nothing on it bringing the same already, and not said no to."""
        inbox = screen['id']
        have, declined = self.features_on(screen), set(self.store.declined(inbox))
        return [(rule, entry) for rule, entry in self._suggested(screen)
                if entry.id not in declined and not self.store.get(inbox, entry.id)
                and not set(entry.manifest['provides']) & have]

    def suggest_card(self, screen):
        """The card above a screen that suggests a plugin for its board's hardware, or None: what is suggested and not
        answered yet. `update`: an update waits for this screen, so a yes comes with it instead of a build now."""
        screen = self.known_board(screen)
        accepted = set(self.store.accepted(screen['id']))
        open_ = [self._suggestion(rule, entry) for rule, entry in self.suggested(screen) if entry.id not in accepted]
        if not open_:
            return None
        return {'plugins': open_, 'update': bool(self.manager.updates.state_for(screen)['available'])}

    async def answer_suggestion(self, inbox, plugin, yes):
        """A person's answer on the card. No: kept, never suggested for this screen again. Yes: with the update that
        waits for the screen, or built now as when a person adds it on the Plugins page."""
        screen = self.screen_of(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        inbox = screen['id']
        if plugin not in {entry.id for _, entry in self.suggested(screen)}:
            raise ValueError(t('addon.errors.plugins.request'))
        if not yes:
            self.store.answer(inbox, plugin, False)
            return {'declined': True}
        state = self.manager.updates.state_for(screen)
        if state['profile'] and state['available']:
            self.store.answer(inbox, plugin, True)
            return {'with_update': True}
        return await self.apply(inbox, {'add': [{'id': plugin, 'source': 'index', 'suggested': True}]})

    async def join_accepted(self, inbox):
        """Before an update's build of this screen: the suggested plugins a person said yes to go into its plugins file,
        so the update brings them and the screen is built once. The ids that joined; settle them with settle_joined."""
        screen = self.screen_of(inbox)
        accepted = set(self.store.accepted(inbox)) if screen else set()
        due = [entry.id for _, entry in self.suggested(screen) if entry.id in accepted] if accepted else []
        if not due:
            return []
        try:
            await self.apply(inbox, {'add': [{'id': plugin, 'source': 'index', 'suggested': True} for plugin in due]}, queue=False)
        except ValueError as error:
            LOG.info('%s does not get %s with this update: %s', inbox, ', '.join(due), error)
            return []
        LOG.info('%s gets %s with this update, as asked on its card', inbox, ', '.join(due))
        return due

    def settle_joined(self, inbox, joined, ok, reason=None, logs=None):
        """The end of the build join_accepted wrote for: on, or failed and out of the plugins file again."""
        if joined:
            running = getattr(getattr(self.manager, 'build_queue', None), 'running', None)
            self._settle_build(inbox, joined, ok, None if ok else reason or (build_reason(logs) if logs else 'build'),
                               getattr(running, 'log', None))

    def start_with(self, file, node, board, chosen, built=None):
        """New screen made the profile `file` of a screen called `node`: what its wizard kept ticked of the plugins
        suggested for its board goes into its plugins file before the first build, and is kept with what was unticked
        until Home Assistant has the screen (adopt_started). Only what suggest_for_board offers is taken, and what is in
        the firmware already.
        `built`: what a prebuilt firmware has in it (docs/PREBUILT.md), [{id, version, ref, parts}], so the screen is known
        to run those releases, also when the index offers a newer one since."""
        chosen = chosen if isinstance(chosen, dict) else {}
        suggested = dict((entry.id, entry) for _, entry in self._suggested({'id': None, 'board': board}))
        offered = {**suggested, **self._listed_for(board, [one['id'] for one in built or []])}
        listed = lambda key: [item for item in chosen.get(key) or [] if isinstance(item, str) and item in offered] \
            if isinstance(chosen.get(key), list) else []
        add = listed('add')
        declined = [plugin for plugin in listed('declined') if plugin not in add]
        records = []
        for plugin in add:
            entry = offered[plugin]
            inside = next((one for one in built or [] if one.get('id') == plugin), None)
            if inside and inside['ref'] != entry.ref:
                entry = Entry(**{**entry.snapshot(), 'raw': {**entry.raw, 'version': inside['version']}, 'ref': inside['ref']})
            records.append({'id': entry.id, 'source': entry.source, 'repo': entry.repo, 'path': entry.path, 'ref': entry.ref,
                            'version': entry.version, 'values': {}, 'state': 'active',
                            **({'suggested': True} if plugin in suggested else {}),
                            'parts': inside['parts'] if inside else [part['id'] for part in entry.manifest['parts'] if part['default']],
                            **({'repo_id': entry.repo_id} if entry.repo_id else {}),
                            'consent': {'permissions': pm.permission_hash(entry.manifest), 'at': int(time.time())}})
            self.keep_snapshot(entry)
        if records:
            self.manager.firmware.save_plugins(file, self.sidecar(None, records, screen={'id': None, 'board': board}))
        self.store.start(node, records, declined)
        return [record['id'] for record in records]

    def adopt_started(self):
        """A screen New screen made is in Home Assistant now: what its wizard chose becomes the screen's own."""
        if not self.store.starting:
            return
        nodes = {meta.get('node') for meta in self.manager.firmware.profile_names().values()}
        screens = {screen.get('node'): screen for screen in self.screens()}
        for node in list(self.store.starting):
            if node not in nodes:
                self.store.forget_start(node)   # its profile was removed before the screen ever came
                continue
            screen = screens.get(node)
            if screen is None:
                continue
            found = self.store.started(node)
            for record in found['plugins']:
                if not self.store.get(screen['id'], record['id']):
                    self.store.put(screen['id'], dict(record, settled=int(time.time())))
            for plugin in found['declined']:
                if not self.store.get(screen['id'], plugin):
                    self.store.answer(screen['id'], plugin, False)
            self.store.forget_start(node)
            self._know_tiles()

    def providers(self, feature, screen):
        """The plugins of the list that bring `feature` and fit this screen, Tessera's own first."""
        found = [entry for entry in self.listed().values()
                 if feature in entry.manifest['provides'] and not self.fits(entry, screen, deep=False)]
        return sorted(found, key=lambda e: (e.label != 'tessera', e.id))

    def newest_for(self, record):
        """{version, ref} of the release an update of this installed plugin builds: from the index for one from the index,
        from its link for a branch or a link; None for a folder (it is always as it is) or one its source no longer has."""
        source = record.get('source', 'index')
        if source == 'folder':
            return None
        entry = (self.links if source in ('link', 'branch') else self.index).get(record['id'])
        return {'version': entry.version, 'ref': entry.ref} if entry else None

    def screens(self):
        """The screens this app knows (the manager's list)."""
        screens = getattr(self.manager, 'screens', None)
        return list(screens() if callable(screens) else [])

    def screen_of(self, inbox):
        """The screen as the manager knows it (None when it is not paired), with the board package its profile builds
        from while it reports no board itself: offline or restarting, its Screen board sensor says nothing, and without
        its board's features a part that needs one (Screen camera's Video, a microphone) fell out of its plugins file,
        so the next build had no video (a reTerminal D1001, 2026-10-27)."""
        screen = self.manager.screen(inbox)
        return self.known_board(screen) if screen else None

    def known_board(self, screen):
        if core.board_of(screen) in core.SHAPES or screen.get('package'):
            return screen
        package_of = getattr(self.manager, 'package_of', None)
        package = package_of(screen) if callable(package_of) else None
        return {**screen, 'package': package} if package else screen
