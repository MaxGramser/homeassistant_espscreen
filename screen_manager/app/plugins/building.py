"""A build with plugins from its turn in the line to what the screen says it runs, and what is left of it when the app
restarts or the screen is away (docs/BUILDS.md)."""
import asyncio
import logging
import re
import time
from pathlib import Path

import ha_notice
from build_failures import build_reason, failed_components, failure_kind
from i18n import screen_t

LOG = logging.getLogger('plugins')


class Building:
    # How long after its start the app waits for a screen's address before a plugin build it restarted during counts as
    # failed: Home Assistant names the screens' addresses within a minute of a start.
    RESUME_WAIT = 600

    def settle(self):
        """What a plugin's record says squared with what its screen runs, for a screen without a build on its way: a
        plugin the screen reports at that version is active (built elsewhere: ESPHome Device Builder, a computer). One
        still building without a build lost its build to a restart of the app (an update of the app, a restart of Home
        Assistant): it is built once more, by itself (`resumed`), since its plugins file already holds it. Only a build
        that was started again and lost again, or a screen without an address long after the start, counts as failed,
        so the editor offers to build again instead of waiting for ever."""
        running = self.running()
        line = getattr(self.manager, 'build_queue', None)
        for inbox, records in self.store.everywhere().items():
            if line and line.on_the_way(screen=inbox):
                continue
            reported = {item['id']: item.get('version') for item in running.get(inbox) or []}
            again = []
            for record in records:
                state = record.get('state', 'active')
                if state in ('building', 'failed') and reported.get(record['id']) == record.get('version'):
                    self._settle_build(inbox, [record['id']], True, None)
                elif state == 'building' and not record.get('resumed') and line is not None:
                    again.append(record)
                elif state == 'building':
                    # The app restarted during its build (twice): the log that build wrote until then is kept on disk.
                    self._settle_build(inbox, [record['id']], False, 'interrupted', self._last_log(inbox))
            if again:
                self._resume(inbox, again)
            self._after_offline(inbox, records)

    def _resume(self, inbox, records):
        """Build a screen once more for the plugins a restart of the app cut off. Its plugins file holds them already; the
        build is the one the person asked for, and ends as any plugin build does (_built), back to what worked when it
        fails. A screen without an address waits until it has one, or fails once RESUME_WAIT has passed."""
        screen = self.manager.screen(inbox)
        profile, host = self.manager.updates.resolve(screen) if screen else (None, None)
        if not profile or not host:
            if time.time() - self.started_at > self.RESUME_WAIT:
                self._settle_build(inbox, [r['id'] for r in records], False, 'interrupted', self._last_log(inbox))
            return
        for record in records:
            self.store.put(inbox, dict(record, resumed=int(time.time())))
        LOG.info('Plugins of %s: the build a restart cut off starts once more (%s)', screen.get('name') or inbox,
                 ', '.join(r['id'] for r in records))
        self._queue(inbox, profile, host, add=[r['id'] for r in records])

    def _after_offline(self, inbox, records):
        """A build that was good but found no screen to take it (kind 'offline') goes once more by itself as soon as the
        screen is back: the editor says it waits for the screen, not that it failed. Once only (`waited`)."""
        back = []
        for record in records:
            failure = record.get('failed_update') if record.get('state', 'active') == 'active' else record
            if not failure or failure.get('kind') != 'offline':
                continue
            once = (inbox, record['id'], failure.get('version') or record.get('version'))
            if failure.get('waited') or once in self._waited:
                continue
            back.append((record, once))
        if not back:
            return
        screen = self.manager.screen(inbox)
        if not screen or not screen.get('online') or not all(self.manager.updates.resolve(screen)):
            return
        self._waited.update(once for _, once in back)
        back = [record for record, _ in back]
        add = []
        for record in back:
            failure = record.get('failed_update') or {}
            if record.get('failed_update'):
                self.store.put(inbox, dict(record, failed_update=dict(failure, waited=int(time.time()))))
                add.append({'id': record['id'], 'source': failure.get('source') or record.get('source', 'index'),
                            'parts': failure.get('parts') or record.get('parts') or [],
                            'values': failure.get('values') or record.get('values') or {}})
            else:
                self.store.put(inbox, dict(record, waited=int(time.time())))
                add.append({'id': record['id'], 'source': record.get('source', 'index'),
                            'parts': record.get('parts') or [], 'values': record.get('values') or {}})
        LOG.info('Plugins of %s: the screen is back, its build goes once more (%s)', screen.get('name') or inbox,
                 ', '.join(item['id'] for item in add))
        task = asyncio.get_event_loop().create_task(self.apply(inbox, {'add': add}))
        task.add_done_callback(lambda done: done.exception() and LOG.warning(
            'Plugins of %s: building again after the screen came back failed: %s', inbox, done.exception()))

    # How often a screen that came back is looked at for what waited for it (settle, _after_offline): a minute, so a
    # screen that was away gets its build soon after it is back. settle only reads the records and the screens' hellos.
    SETTLE_EVERY = 60

    async def resume_after_start(self):
        """After a start: what a restart cut off is built once more as soon as its screen has an address (settle), also
        while nobody opens the editor; from then on, every SETTLE_EVERY seconds, a screen that came back gets what
        waited for it."""
        while time.time() - self.started_at <= self.RESUME_WAIT + 60:
            await asyncio.sleep(30)
            try:
                self.settle()
            except Exception:   # the next look, or the editor's, settles it
                LOG.exception('Plugins: settling after the start')
            if not any(r.get('state') == 'building' for records in self.store.everywhere().values() for r in records):
                break
        while True:
            await asyncio.sleep(self.SETTLE_EVERY)
            try:
                self.settle()
            except Exception:
                LOG.exception('Plugins: settling')

    # How long a screen gets after a plugin build to restart and say it runs what was built (verify).
    VERIFY_WAIT = 240

    VERIFY_POLL = 5

    async def _build(self, build):
        """A plugin build's turn: the screen's firmware with its plugins file, installed over Wi-Fi. A build that stopped on
        the network (a download that did not come) goes once more by itself. Then the screen restarts, and the build waits
        until it says it runs what was built (`verify`): only then is it done."""
        line = self.manager.build_queue
        step = {'file': build.file, 'action': 'install', 'target': build.target}
        ok = await line.step(step)
        logs = list(getattr(self.manager.firmware, 'logs', None) or [])
        stage = ((getattr(self.manager.firmware, 'job', None) or {}).get('stage'))
        if not ok and stage != 'upload' and failure_kind(logs) == 'network':
            self.manager.firmware.logs.append('A download did not come: the build goes once more.')
            build.retried = True
            ok = await line.step(step)
        if not ok:
            return 'failed'
        build.verified = await self._verify(build)
        return 'success'

    async def _verify(self, build):
        """Whether the screen, after its restart, says it runs the plugins this build brought at their versions: True,
        False when it came back without them (one crashed at boot: the editor offers the version before), None when it
        cannot tell (a firmware without plugins, a screen that stays away)."""
        inbox = build.screen
        wanted = {}
        for plugin in build.plugins['add']:
            record = self.store.get(inbox, plugin)
            if record:
                wanted[plugin] = record.get('version')
        if not wanted or inbox not in getattr(self.manager, 'page_senders', {}):
            return None
        build.phase = 'verify'
        # The screen restarts and is checked: that is waiting, not building, so the slot goes to the next build.
        self.manager.build_queue.handoff(build)
        # The screen restarts with the new firmware: it drops off (no hello) and says hello again with what it runs.
        gone = False
        deadline = time.monotonic() + self.VERIFY_WAIT
        while time.monotonic() < deadline:
            await asyncio.sleep(self.VERIFY_POLL)
            running = self.running()
            if inbox not in running:
                gone = True
                continue
            reported = {item.get('id'): item.get('version') for item in running[inbox] or []}
            if all(reported.get(p) == v for p, v in wanted.items()):
                return True
            if gone:
                return False   # back after its restart, without them
        return None

    def _built(self, build):
        """What the end of a build of this screen (a plugin build, or the update it became one with) means for the
        plugins it brought: whether the screen's firmware with them went on. A plugin asked for again while it built is
        settled by the build that waits for it."""
        if build.state in ('interrupted', 'retry'):
            # The app stops (BuildQueue.close), or the build goes once more at the end of the line (Updater.run_build,
            # which hands its plugins on): the plugins stay `building` until a build of them ends for real.
            return
        later = self.manager.build_queue.waiting(build.file)
        again = set(later.plugins['add']) if later else set()
        ok = build.installed
        reason = None if ok else (build_reason(build.logs) if build.logs else str(build.reason or build.state))
        kind = None
        if not ok and build.state == 'cancelled':
            # A person cancelled it (GitHub #499): the screen still runs what it ran, as after a failure, but nothing
            # is to blame and Home Assistant hears nothing of it. The plugin stays listed, to build again.
            reason = kind = 'cancelled'
        elif not ok:
            blamed = bool(build.logs and self.blame(build.screen, build.logs))
            kind = failure_kind(build.logs, build.memory, blamed)
        self._settle_build(build.screen, [p for p in build.plugins['add'] if p not in again], ok, reason, build.log,
                           kind=kind, verified=build.verified)

    def _settle_build(self, inbox, added, ok, reason, log=None, kind=None, verified=None):
        """What a build's end means for the plugins it added. Built: they are active and what came before is forgotten.
        Failed: the screen still runs what it ran, so the plugins file goes back to that, and the next build of this screen
        (an update of the core, Device Builder) does not fail on the same plugin. A new plugin stays listed as failed,
        out of the file, until the person tries again or removes it; an update goes back to the version that worked and
        remembers which one failed, so the editor can say so and offer it again."""
        rewrite = False
        for plugin in added:
            record = self.store.get(inbox, plugin)
            if not record:
                continue
            if ok:
                # What ran before stays known (`before`), so a version that does not run well goes back with one tap
                # (go_back); its files are kept as its snapshot.
                before = record.get('previous')
                for key in ('previous', 'failed_update', 'reason', 'log', 'resumed', 'kind', 'before', 'verified'):
                    record.pop(key, None)
                if before and before.get('version') != record.get('version'):
                    record['before'] = {k: v for k, v in before.items() if k not in ('before', 'previous', 'failed_update')}
                if verified is not None:
                    record['verified'] = verified
                # `settled`: when it went on, so the screen gets its reboot before its hello is held against it (runs).
                self.store.put(inbox, dict(record, state='active', settled=int(time.time())))
            elif record.get('previous'):
                back = dict({k: v for k, v in record['previous'].items() if k != 'resumed'}, state='active',
                            failed_update={'version': record.get('version'), 'ref': record.get('ref'), 'reason': reason,
                                           'log': log, 'kind': kind or (reason if reason in ('interrupted', 'cancelled') else None),
                                           'source': record.get('source'), 'parts': record.get('parts'),
                                           'values': record.get('values')})
                self.store.put(inbox, back)
                rewrite = True
            else:
                # The build's log kept on disk (build_logs.py): the editor offers it with the failure.
                self.store.put(inbox, {**{k: v for k, v in record.items() if k != 'resumed'}, 'state': 'failed',
                                       'reason': reason, 'log': log,
                                       'kind': kind or (reason if reason in ('interrupted', 'cancelled') else None)})
                rewrite = True
        if rewrite:
            self._know_tiles()
            self.rewrite_sidecar(inbox)
        self._tell_home_assistant(inbox, ok, added, reason, kind)

    def _tell_home_assistant(self, inbox, ok, added, reason, kind=None):
        """A plugin build that failed is said in Home Assistant too (a notification, one per screen), for whoever does not
        have the editor open; one that built takes it away again. A restart of the app is no failure: its build goes once
        more by itself; nor is a build a person cancelled."""
        if not added or reason in ('interrupted', 'cancelled'):
            return
        try:
            loop = asyncio.get_running_loop()
        except RuntimeError:
            return
        ha = getattr(self.manager, 'ha', None)
        key = f'tessera_plugins_{re.sub(r"[^a-z0-9_]+", "_", str(inbox).lower())}'
        if ok:
            loop.create_task(ha_notice.dismiss(ha, key))
            return
        screen = self.manager.screen(inbox) or {}
        names = ', '.join(self.known(p, inbox).text('name') if self.known(p, inbox) else p for p in added)
        name = screen.get('name') or inbox
        # Built, but the screen was away: it waits for the screen and installs by itself (_after_offline), no failure.
        message = (screen_t('addon.notify.plugin_waits', names=names, screen=name) if kind == 'offline' else
                   screen_t('addon.notify.plugin_failed', names=names, screen=name, reason=str(reason or '').split('\n')[0]))
        loop.create_task(ha_notice.show(ha, key, message))

    def _last_log(self, inbox):
        """The newest kept build log of a screen's profile (build_logs.py), or None."""
        logs = getattr(self.manager, 'build_logs', None)
        try:
            screen = self.manager.screen(inbox)
            profile = self.manager.updates.resolve(screen)[0] if screen and logs else None
            return logs.latest(Path(str(profile)).name) if profile else None
        except Exception:   # no log is no reason to keep a plugin building
            return None

    def blame(self, inbox, logs):
        """The plugin of this screen a failed build stopped on: a compiler error in one of its components, which are
        named after it (`tap_sound`, `tap_sound_player`). {'id', 'name', 'version', 'update'}, with `update` the version
        on offer when it is another than the one built, or None when no plugin of this screen is to blame."""
        broken = failed_components(logs)
        for record in self.store.of(inbox) if broken else []:
            plugin = record.get('id') or ''
            if not any(name == plugin or name.startswith(plugin + '_') for name in broken):
                continue
            entry, source = self.known(plugin, inbox), record.get('source', 'index')
            # The same newer release the editor offers (hasUpdate in web/src/stores/plugins.ts): a test of a branch by
            # its commit, a release by its version; a folder is built as it is.
            offer = None if source == 'folder' else (self.links if source in ('link', 'branch') else self.index).get(plugin)
            newer = offer and (offer.ref != record.get('ref') if source == 'branch' else offer.version != record.get('version'))
            update = offer.version if newer else None
            return {'id': plugin, 'name': entry.text('name') if entry else plugin, 'version': record.get('version'),
                    'update': update}
        return None
