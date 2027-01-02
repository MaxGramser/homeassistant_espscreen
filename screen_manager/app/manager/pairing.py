"""A screen that comes, changes its name or goes: into Home Assistant with its actions allowed and in its room, followed
when it is renamed, and out again (docs/EASY_SETUP.md, chapter 3)."""
import asyncio
import contextlib
import logging
import re

from aiohttp import ClientError

import ha_pairing
import screen_rooms
import screen_starts
from core import entity_slug, inbox_prefix, NAME_TILE_SETTINGS
from home_assistant.answers import Refused
from i18n import t

LOG = logging.getLogger('screen_manager')


class Pairing:
    def boot_pairing(self):
        # Screens this app made, added to Home Assistant with their actions allowed once it finds them (app 0.4.73).
        self.pairing = ha_pairing.Pairing()
        self._pairing_trouble = None
        # The room New screen asked for, until Home Assistant has the screen.
        self.rooms = screen_rooms.ScreenRooms(self.path.parent / 'screen-rooms.json')
        # The settings a new screen starts with on its glass, until they are on it.
        self.starts = screen_starts.ScreenStarts(self.path.parent / 'screen-starts.json')
        # Inbox entity ids seen this run with their Home Assistant device, and old inbox ids that a screen
        # now reports under a new id (see follow_renamed_inboxes); the updater follows a screen through them.
        self._inbox_devices, self.aliases = {}, {}

    def taken_names(self):
        """The names the screens this app knows already carry (app 0.2.123): `nodes` their ESPHome names, which Home
        Assistant turns into `esphome.<node>_...` actions, and `prefixes` the starts Home Assistant gave their entity
        ids, which an automation types as `switch.<screen>_...`. A new screen may take neither (core.name_clash)."""
        nodes, prefixes = set(), set()
        for meta in self.firmware.profile_names().values():
            if meta.get('node'):
                nodes.add(str(meta['node']).lower())
            if meta.get('friendly'):
                prefixes.add(entity_slug(meta['friendly']))
        for screen in self.screens():
            if screen.get('node'):
                nodes.add(str(screen['node']).lower())
            if screen.get('device_id'):
                prefixes |= set(self.device_prefixes(screen['device_id']))
            for name in (screen.get('device'), screen.get('name')):
                if name:
                    prefixes.add(entity_slug(name))
        return {'nodes': sorted(nodes), 'prefixes': sorted(name for name in prefixes if name)}

    def follow_renamed_inboxes(self, items):
        """Keep a screen's layout and update history when its inbox entity gets a new entity id.

        Firmware 0.2.34 renamed the inbox from "Tegelinstellingen" to "Tile settings". Home Assistant then
        removes the old entity and registers the renamed one under a new id, which would orphan the layout
        stored under the old id. The screen is recognised by its device: an inbox this run saw on the same
        device, or (after a restart) a stored inbox id that carries one of the device's entity id prefixes."""
        current = {item['entity_id']: item.get('device_id') for item in items
                   if item.get('platform') == 'esphome' and item['entity_id'].startswith('text.') and item.get('device_id')
                   and item.get('original_name') in NAME_TILE_SETTINGS and not item.get('disabled_by')}
        # Pending migrations belong to the same device too. A renamed inbox may
        # be the first opportunity to obtain its verified grid after an update.
        stored = (set(self.store.records()) | set(self.updates.hosts) | set(self.updates.results)) - set(current) - set(self.aliases)
        for new, device in current.items():
            olds = {old for old, seen in self._inbox_devices.items() if seen == device and old not in current}
            candidates = [old for old in stored if inbox_prefix(old) is not None]
            if candidates:
                prefixes = self.device_prefixes(device)
                olds |= {old for old in candidates if inbox_prefix(old) in prefixes}
            for old in sorted(olds - set(self.aliases)):
                self.rename_inbox(old, new)
        self._inbox_devices.update(current)

    def rename_inbox(self, old, new):
        """Move everything kept under an old inbox id to the id the same screen reports under now."""
        moved = []
        records = self.store.records()
        if old in records and new not in records:
            self.store.rename(old, new)
            moved.append('layout')
        elif old in records:
            LOG.warning('Screen %s already has a layout; the one stored under %s stays untouched', new, old)
        self.page_senders.pop(old, None)
        self.storage.forget(old)
        self.page_capabilities.forget(old)
        self.page_values.pop(old, None)
        self.icons.renamed(old, new)
        if self.updates.renamed(old, new):
            moved.append('update history')
        for store in (self.sent, self.status, self.last, self.pinged):
            store.pop(old, None)
        self.aliases = {**{key: (new if value == old else value) for key, value in self.aliases.items()}, old: new}
        self._inbox_devices.pop(old, None)
        LOG.info('Screen %s now reports as %s%s', old, new, f"; moved its {' and '.join(moved)}" if moved else '')
        if moved:
            self.store.retry_migrations()
            self.history_wake.set()
            self.ha.changed.set()
            self.notify()

    def forget_inbox(self, inbox):
        """Everything this app kept for a screen that is gone for good: its layout with its settings, its update
        history, and what the sync loop remembered about it. The mirror of `rename_inbox` (app 0.2.112)."""
        self.store.forget(inbox)
        self.page_senders.pop(inbox, None)
        self.storage.forget(inbox)
        self.page_capabilities.forget(inbox)
        self.page_values.pop(inbox, None)
        self.updates.forget(inbox)
        for store in (self.sent, self.status, self.last, self.pinged, self.published, self.retry_at, self.retries):
            store.pop(inbox, None)
        self.aliases = {key: value for key, value in self.aliases.items() if inbox not in (key, value)}
        self._inbox_devices.pop(inbox, None)
        self._screens_key = None

    async def allow_actions(self, inbox):
        """Let a screen perform Home Assistant actions (app 0.4.73): the switch in its ESPHome integration's Configure
        dialog, which Home Assistant leaves off for a new device. The editor's notice offers it when Home Assistant
        ignored a tap of this screen."""
        inbox = self.aliases.get(inbox, inbox)
        screen = self.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        entry = await self.entry_of(screen, 'addon.errors.allow_actions.no_entry')
        try:
            allowed = await ha_pairing.allow_actions(self.ha, entry)
        except Refused as error:
            raise ValueError(error.detail or t('addon.errors.allow_actions.failed')) from error
        except ClientError as error:
            raise ValueError(t('addon.errors.allow_actions.failed')) from error
        if not allowed:
            raise ValueError(t('addon.errors.allow_actions.failed'))
        LOG.info('%s may perform Home Assistant actions', screen['name'])
        return {'allowed': True, 'name': self.labels.get(screen.get('device_id')) or screen['name']}

    async def pair_screens(self):
        """One look of pairing_loop: the screens this app made (their profiles with the key New screen wrote), against
        what Home Assistant has and has found."""
        # `installed`: its firmware went on (by the app or from the browser). The moment it does, and once as the app
        # starts, is when a look for it is worth the most.
        installed = getattr(self.firmware, 'installed', set())
        ours = {meta['node']: {'api_key': meta['api_key'], 'friendly': meta.get('friendly') or meta['node'], 'installed': file in installed}
                for file, meta in self.firmware.profile_names().items()
                if meta.get('screen') and meta.get('node') and ha_pairing.usable_key(meta.get('api_key'))}
        await self.pairing.run(self.ha, ours, self.screens())

    async def settle_rooms(self):
        """The other half of a look of pairing_loop: a screen Home Assistant has now stands in the room New screen asked for."""
        if not self.rooms.rooms:
            return
        nodes = {meta.get('node') for meta in self.firmware.profile_names().values()}
        screens = {screen['node']: screen['device_id'] for screen in self.screens() if screen.get('node') and screen.get('device_id')}
        await self.rooms.settle(self.ha, screens, nodes, Refused)

    async def settle_starts(self):
        """And its first settings: a screen that is there now gets the start of its glass (screen_starts.py)."""
        if not self.starts.boards:
            return
        nodes = {meta.get('node') for meta in self.firmware.profile_names().values()}
        screens = {screen['node']: screen for screen in self.screens() if screen.get('node')}
        await self.starts.settle(screens, nodes, self.settings_view, self.change_settings)

    async def pairing_loop(self):
        """Adds the screens this app made to Home Assistant as soon as it finds them on the network, and lets them
        perform actions (ha_pairing.py, app 0.4.73)."""
        told = getattr(self.ha, 'issues_changed', None) or asyncio.Event()
        while True:
            # A look every few seconds, and at once when Home Assistant reports that it ignored a screen's tap.
            with contextlib.suppress(TimeoutError):
                await asyncio.wait_for(told.wait(), ha_pairing.INTERVAL)
            if told.is_set():
                told.clear()
                self.pairing.issues_due = True
            if not self.ha.online or not self.ha.registry:
                continue
            try:
                await self.pair_screens()
                await self.settle_rooms()
                await self.settle_starts()
                self._pairing_trouble = None
            except (ClientError, ConnectionError, TimeoutError, OSError, ValueError) as error:
                # Said once, not every five seconds while Home Assistant stays away.
                if self._pairing_trouble != type(error).__name__:
                    LOG.info('Adding new screens to Home Assistant waits (%s)', type(error).__name__)
                self._pairing_trouble = type(error).__name__
            except Exception:   # a slip in one round never ends the app: every loop under main()'s gather keeps going
                LOG.exception('Adding new screens to Home Assistant failed this round')

    def known_board(self, mac):
        """The device Home Assistant already has for a board, by the board's MAC (app 0.4.96): Home Assistant keeps one
        ESPHome device per MAC, so a board flashed again under a new name cannot be added while its old device is
        there (it answers `already_configured`, then asks the old device's key of the new firmware, for ever). New screen
        asks this before it builds, with the MAC esptool read from the chip, and offers to install the old screen again
        or to replace it. None when Home Assistant has no device with that MAC."""
        wanted = str(mac or '').strip().lower()
        if not re.fullmatch(r'([0-9a-f]{2}:){5}[0-9a-f]{2}', wanted):
            return None
        # Every device with that MAC: a board can have two (a reTerminal D1001's camera stands on a device of its own
        # beside the screen's, with the screen's MAC), so the screen's device names it, and the integrations of all of
        # them go when it is replaced.
        devices = [d for d in getattr(self.ha, 'devices', None) or [] if isinstance(d, dict)
                   and any(isinstance(c, (list, tuple)) and len(c) == 2 and c[0] == 'mac' and str(c[1]).lower() == wanted
                           for c in d.get('connections') or [])]
        if not devices:
            return None
        ids = {d.get('id') for d in devices}
        screen = next((s for s in self.screens() if s.get('device_id') in ids), None)
        first = next((d for d in devices if d.get('id') == (screen or {}).get('device_id')), devices[0])
        name = (screen or {}).get('name') or first.get('name_by_user') or first.get('name') or wanted
        entries = sorted({e for d in devices for e in d.get('config_entries') or [] if isinstance(e, str)})
        # The profile this app builds that screen from, so New screen installs it again itself, on the port it holds
        # (app after 0.4.101); None for a screen built elsewhere, which Firmware & USB cannot build either.
        file = self.updates.resolve(screen, self.firmware.profile_names())[0] if screen else None
        return {'known': True, 'mac': wanted, 'name': name, 'node': (screen or {}).get('node'), 'file': file,
                'screen': (screen or {}).get('id'), 'device_id': first.get('id'), 'device_ids': sorted(ids),
                'entries': entries}

    async def replace_known_board(self, mac, by):
        """Take the old screen of a board out, so the screen flashed onto it under a new name can be added
        (known_board). A screen of this app's goes the way its own Remove takes it (remove_screen: out of Home
        Assistant, its YAML out of the ESPHome folder, everything this app kept for it): the board is erased and
        taken over, so its old keys are good for nothing, and a profile left behind showed as a screen still waiting
        for its firmware (app 0.4.96). A device Home Assistant has without a screen of ours loses its ESPHome
        integrations. `by` names the new profile, which has to be one this app wrote."""
        if not isinstance(by, str) or by not in self.firmware.profile_names():
            raise ValueError(t('addon.errors.firmware.profile_missing'))
        # The registry as Home Assistant has it now, not as this app last saw it: the device and its integrations
        # changed since (a pairing a minute ago), and a stale list found nothing to remove on 2026-11-03.
        await self.ha.registries()
        known = self.known_board(mac)
        if not known:
            raise ValueError(t('addon.errors.not_paired'))
        if known.get('screen'):
            gone = await self.remove_screen(known['screen'])
            LOG.info('%s was replaced by %s: removed as a screen', known['name'], by)
            return {'replaced': known['name'], 'by': by, 'entries': 1, 'profile': gone.get('profile')}
        entries = await self.ha.esphome_entries()
        mine = {e for e in known['entries'] if e in entries}
        # The device's entities name their integration too, when the device's own list is behind.
        mine |= {item.get('config_entry_id') for item in getattr(self.ha, 'registry', None) or []
                 if isinstance(item, dict) and item.get('device_id') in known['device_ids']
                 and item.get('config_entry_id') in entries}
        if not mine:
            raise ValueError(t('addon.errors.remove.gone'))
        for entry in sorted(mine):
            await self.ha.delete_config_entry(entry)
        LOG.info('%s was replaced by %s: its device left Home Assistant (%d integration%s)', known['name'], by,
                 len(mine), '' if len(mine) == 1 else 's')
        return {'replaced': known['name'], 'by': by, 'entries': len(mine)}

    async def remove_screen(self, inbox):
        """Remove a screen for good (app 0.2.112): out of Home Assistant, its own YAML out of the ESPHome folder,
        and everything this app kept for it. The mirror of New screen.

        Home Assistant goes first: while it refuses, nothing here is lost. A screen that is still running
        announces itself to Home Assistant again, which is what the page says before it asks."""
        inbox = self.aliases.get(inbox, inbox)
        screen = self.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        profile, _ = self.updates.resolve(screen)
        # A build of this screen that runs keeps it until it ends; what only waits goes with the screen.
        if any(build.state == 'running' for build in self.build_queue.on_the_way(screen=inbox)
               + (self.build_queue.on_the_way(file=profile) if profile else [])):
            raise ValueError(t('addon.errors.updates.busy'))
        entry = await self.entry_of(screen)
        # Its video is an integration of its own on the same device (screen_video.py), found while the device is there.
        videos = self.videos.entries_of(self.ha, screen.get('device_id'))
        await self.ha.delete_config_entry(entry)
        LOG.info('Removed %s from Home Assistant', screen['name'])
        # From here Home Assistant no longer has the screen, so nothing below may stop the rest: what could not be
        # removed is named in the answer instead, and the page says so.
        for video in videos:
            try:
                await self.ha.delete_config_entry(video)
            except (Refused, ClientError, ConnectionError, TimeoutError, OSError, ValueError) as error:
                LOG.warning('The video of %s stays in Home Assistant (%s)', screen['name'], type(error).__name__)
        self.videos.tried.pop(screen.get('device_id'), None)
        for build in self.build_queue.line[:]:
            if build.screen == inbox or (profile and build.file == profile):
                self.build_queue.drop(build)
        left = []
        if profile:
            try:
                await self.firmware.delete_profile(profile)
            except (OSError, ValueError) as error:
                LOG.warning('The profile %s of %s stays (%s)', profile, screen['name'], error)
                left.append(profile)
                profile = None
        for sensor in self.layout_sensors(screen):
            with contextlib.suppress(ClientError, ConnectionError, TimeoutError, OSError):
                await self.ha.remove_state(sensor)
        self.forget_inbox(inbox)
        self.plugins.forget_screen(inbox)
        self.icons.forget_screen(inbox)
        self.sounds.forget_screen(inbox)
        self.board_steps.forget_screen(inbox)
        self.labels.forget(screen.get('device_id'))
        self.hangs.forget(screen.get('device_id'))
        self.savers.forget(screen.get('device_id'))
        self.locks.forget(screen.get('device_id'))
        # The registry again at once, so the screen leaves the page now instead of when Home Assistant's own
        # event arrives; the editor opens another screen as soon as it does.
        with contextlib.suppress(ConnectionError, TimeoutError, OSError, ValueError):
            await self.ha.registries()
        self.ha.changed.set()
        self.notify()
        return {'removed': True, 'name': screen['name'], 'profile': profile, 'kept': left}
