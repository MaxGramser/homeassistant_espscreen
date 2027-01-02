"""The line of everything that builds in the app (docs/BUILDS.md).

Everything that builds goes through this line: a firmware update (one screen, Update all, the nightly round), a plugin
build, New screen, and Firmware & USB with its YAML check. Nothing is refused because something else builds; it waits its
turn, and the page says so. This machine compiles one firmware at a time; every free build server compiles one beside it
(build_places.py), so as many screens build at once as there are servers.

A build is what was asked for one profile, with the steps of its kind (`run`): an update installs, waits for the screen
and may go over a bridge, a plugin build installs and then settles its plugins, Firmware & USB runs one ESPHome action.

- Order: as asked, except that what a person follows on the page (`attended`: New screen, Firmware & USB, the YAML
  check) goes before the updates and plugin builds that wait. The first that can start does (`_start_next`). A build that
  runs is never stopped for another.
- One build per screen: what is asked for a profile that already waits joins that build (`join`): a plugin build and an
  update of one screen are one build, since an update builds the screen's plugins file too. A build that runs takes
  nothing more (it may have read its YAML already); what is asked meanwhile waits for a build after it, so a profile is
  never built twice at once.
- Every build has an id, and the last ones that ended stay (`ENDED`) with their outcome and their log, so whoever
  follows one (the page, a test) reads how it ended, also when the next build started at once. The line goes to the
  page with every live answer (`payload`, the inventory's `line`), and every change of it asks for one (`_changed`).
- A round (Update all, the nightly round) is several builds that belong together: one that fails ends the ones of its
  round that still wait, so a bad build never reaches the next screen. A build someone asked for apart as well (a
  screen's own Update, a plugin) no longer counts in the round, so it is never left out for another screen's failure.
- A build has a place while it works: this machine, or a build server. It keeps this machine between its steps, so
  nothing else starts between two steps of an update, and gives it up while it only waits (`handoff`: its screen restarts
  and is checked, or it waits for its turn to install in a round). Its next ESPHome step asks for a place again, before
  anything that waits in the line (`take`).
- Drawing a plugin for the editor (`drawing`, plugins/drawing.py) is a build in this line too: it keeps the machine busy
  as an ESPHome build does, so the two never run together here. While the firmware is compiled on a build server a
  drawing runs beside it. Never two drawings at once.
- A person can cancel a build (`cancel`, GitHub #499): one that waits leaves the line, one that runs is stopped (its
  ESPHome with it, and its job on its build server). It ends `cancelled`, never `failed`: its round goes on, and the
  builds beside it do not notice.
"""
import asyncio
import collections
import contextvars
import itertools
import logging
import time

from build_places import HERE, Places, Seat
from i18n import shown, t

LOG = logging.getLogger('screen_manager')

# The kinds of build, as the page names them (Manager.builds `by`): an update joins anything of its screen that waits,
# since it builds the same profile and does more.
KINDS = ('update', 'plugins', 'icons', 'install', 'check', 'drawing')
# The kinds that put nothing on a screen: no screen is "being built" for them (Manager.builds).
FOR_NO_SCREEN = ('check', 'drawing')
WAITING, RUNNING = 'queued', 'running'
# 'retry': it ended without saying anything about its firmware and goes once more at the end of the line (Updater).
# 'cancelled': a person stopped it (BuildQueue.cancel).
ENDS = ('success', 'failed', 'skipped', 'interrupted', 'retry', 'cancelled')
# The build whose steps run in this task (BuildQueue._run): a step asks its place for this build.
CURRENT = contextvars.ContextVar('build', default=None)


def need_of(action):
    """The place an ESPHome action begins at."""
    return 'compile' if action in ('build', 'download', 'install') else 'machine'


class Round:
    """Builds that belong together (Update all, the nightly round): one that fails ends the rest of its round."""

    def __init__(self, automatic=False):
        self.automatic, self.builds = automatic, []

    async def wait(self):
        """Until every build of the round ended, also one that joined it later (a screen once more, Updater.run_build)."""
        while not all(build.done.is_set() for build in self.builds):
            await next(build for build in self.builds if not build.done.is_set()).done.wait()


class Build:
    """One build in the line: the profile it builds, what asked for it and its steps (`run`, a coroutine function that
    gets the build and returns how it ended: 'success', 'failed' or 'skipped')."""

    def __init__(self, number, by, file, run, screen=None, action='install', target='', attended=False, round=None,
                 plugins=None, draws=None):
        if by not in KINDS:
            raise ValueError(by)
        self.id, self.by, self.file, self.run = number, by, file, run
        self.screen, self.action, self.target, self.attended, self.round = screen, action, target, attended, round
        # What the build brings for the screen's plugins (Plugins.apply): settled once it ends (`ends`).
        self.plugins = {'add': list((plugins or {}).get('add') or []), 'remove': list((plugins or {}).get('remove') or [])}
        # Starts from an empty build folder (Plugins.apply: a plugin's parts changed). ESPHome writes a file a component
        # adds to the build folder and never takes it away again; it wipes the folder only when a component is gone. So
        # a part that needs what an earlier build put a placeholder for (Screen camera's video and the empty esp_h264 of
        # its JPEG-only builds) would find the placeholder.
        self.fresh = bool((plugins or {}).get('fresh'))
        # Brings the icons the screen's plugins file was just written with (screen_icons.py).
        self.icons = by == 'icons'
        # The plugin a drawing is of (plugins/drawing.py): {'plugin', 'name', 'version', 'key'}, and how far it is, in percent.
        self.draws, self.percent = draws, None
        self.fetches = False                   # a drawing that has its tools fetched first
        self.state, self.phase, self.reason = WAITING, None, None
        self.asked, self.started, self.finished = time.time(), None, None
        # Whether the profile itself went onto the screen (an install of `file` that succeeded, not its bridge's): what a
        # plugin build's outcome follows, also when an update's check afterwards fails.
        self.installed = False
        self.job = None     # its ESPHome step that runs, or ran last (firmware/job.py)
        self.logs = []      # the lines of its steps that ended
        # Whether its screen said after it that it runs what was built (True, False, or None when it could not tell);
        # whether a download that did not come was tried once more.
        self.verified, self.retried = None, False
        # Its try in a round: 2 is the screen once more at the end of the line after a failure that said nothing about
        # its firmware (Updater.run_build); a second such failure is a failure.
        self.attempt = 1
        # A person cancelled it (BuildQueue.cancel): it ends `cancelled`, whatever its steps were doing.
        self.cancelled = False
        self.prebuilt = False   # puts on the firmware GitHub made ahead: nothing is compiled
        self.log = None     # the key of its log kept on disk (build_logs.py), from its first ESPHome step
        # What its steps before this one said of where its compile ran (`WHERE`): an upload after it says nothing of it.
        self.compiled = {}
        self.ends = []      # called with the build once it ended, whatever the outcome
        self.done = asyncio.Event()
        self.task, self.entered = None, False   # its steps (BuildQueue._run), and whether they began

    # Where its compile runs (build_server/): 'server' with the server's name, or 'here' with the reason (`fallback`) no
    # server made it. Nothing for a build that never asked one.
    WHERE = ('where', 'server', 'fallback')

    @property
    def stepped(self):
        """Whether it ran an ESPHome step."""
        return self.job is not None

    @property
    def facts(self):
        """What its last ESPHome step says of itself: the step it is at, its memory, and where it was compiled."""
        now = self.job.facts if self.job else {}
        return {**now, **({} if now.get('where') else self.compiled)}

    @property
    def memory(self):
        return self.facts.get('memory')

    @property
    def step_logs(self):
        """The lines of its last ESPHome step."""
        return list(self.job.logs) if self.job else []

    def began(self, job):
        self.compiled = {key: self.facts.get(key) for key in self.WHERE}
        self.job = job

    def needs(self):
        """The place its first step takes (build_places.NEEDS)."""
        if self.by == 'drawing':
            return 'drawing'
        return 'machine' if self.prebuilt else need_of(self.action)

    def join(self, other):
        """What is asked for this profile while this build waits joins it. An update brings what a plugin build brings
        and more, so the build becomes the update: its steps, its round."""
        if other.by == 'update' and self.by != 'update':
            self.by, self.run, self.screen = 'update', other.run, other.screen or self.screen
        # The round that asked waits for this build now. It counts in a round only while everything asked for it came
        # with that round: what someone asked apart is never left out because another screen of the round failed.
        if other.round:
            other.round.builds = [self if build is other else build for build in other.round.builds]
        if self.round is not other.round:
            self.round = None
        for key in ('add', 'remove'):
            self.plugins[key] = sorted(set(self.plugins[key]) | set(other.plugins[key]))
        self.fresh = self.fresh or other.fresh
        self.icons = self.icons or other.icons
        # A plugin taken off now is no longer added, and the other way round.
        self.plugins['add'] = [p for p in self.plugins['add'] if p not in other.plugins['remove']]
        self.plugins['remove'] = [p for p in self.plugins['remove'] if p not in other.plugins['add']]
        self.ends += [end for end in other.ends if end not in self.ends]


class BuildQueue:
    ENDED = 8
    # The lines a build keeps in memory, of all its steps together (the whole log is on disk, build_logs.py).
    LOG_LINES = 600

    def __init__(self, manager):
        self.manager = manager
        self.line = []
        self.started = []      # the builds that run, in the order they started
        self.places = Places(lambda: getattr(self.manager, 'build_servers', None))
        # While the build files are cleaned up (build_files.py) nothing starts: what is asked waits until `release`.
        self.held = False
        self.ended = collections.deque(maxlen=self.ENDED)
        self._numbers = itertools.count(1)

    @property
    def firmware(self):
        return self.manager.firmware

    @property
    def running(self):
        """The builds that work now, in the order they started; those that only wait for something are `aside`."""
        return [build for build in self.started if self.places.of(build)]

    @property
    def aside(self):
        return [build for build in self.started if not self.places.of(build)]

    # ---- asking ----
    def add(self, by, file, run, *, screen=None, action='install', target='', attended=False, round=None, plugins=None,
            draws=None, join=True, prebuilt=False):
        """A build for `file`; the one that already waits for it when the two are one build (see the module). Returns the
        build that will do it."""
        build = Build(next(self._numbers), by, file, run, screen, action, target, attended, round, plugins, draws)
        build.prebuilt = prebuilt
        if round is not None:
            round.builds.append(build)
        waiting = self.waiting(file) if join and file and not attended else None
        if waiting:
            waiting.join(build)
            build = waiting
        elif attended:
            # After the other builds a person follows, before the updates and plugin builds that wait.
            at = next((i for i, other in enumerate(self.line) if not other.attended), len(self.line))
            self.line.insert(at, build)
        else:
            self.line.append(build)
        self.wake()
        return build

    def attended(self, data, by=None):
        """One ESPHome action that a person follows on the page (New screen, Firmware & USB, the YAML check), checked
        before it waits so a wrong address or port is said at once."""
        self.firmware.check(data)
        kind = by or ('check' if data.get('action') == 'validate' else 'install')
        same = next((b for b in self.line if b.attended and b.file == data['file'] and b.action == data['action']
                     and b.target == (data.get('target') or '')), None)
        if same:
            return same   # asked twice (a second click): it waits once
        request = {'file': data['file'], 'action': data['action'], **({'target': data['target']} if data.get('target') else {})}
        # The revision the browser read from the chip on the cable goes with it (Firmware.start, docs/CHIP_REVISIONS.md).
        if data.get('chip_revision') is not None:
            request['chip_revision'] = data['chip_revision']
        # Whether the firmware GitHub made ahead goes on, or one built here (docs/PREBUILT.md).
        request['prebuilt'] = self.firmware.takes_prebuilt(data)

        async def run(build):
            return 'success' if await self.step(request) else 'failed'
        build = self.add(kind, data['file'], run, action=data['action'], target=data.get('target') or '', attended=True,
                         prebuilt=request['prebuilt'])
        return build

    # ---- what there is ----
    def on_the_way(self, file=None, screen=None, by=None):
        """The builds that run or wait, running first, for a profile, a screen and/or a kind."""
        builds = [*self.running, *self.aside, *self.line]
        return [b for b in builds if (file is None or b.file == file) and (screen is None or b.screen == screen)
                and (by is None or b.by == by)]

    def waiting(self, file):
        """The build that waits for this profile and takes what more is asked for it: never one a person follows."""
        return next((b for b in self.line if b.file == file and not b.attended), None)

    def drawing(self, key):
        """The drawing of this plugin's code that runs or waits: asked twice (a second click), it is made once."""
        return next((b for b in self.on_the_way(by='drawing') if b.draws['key'] == key), None)

    def find(self, number):
        return next((b for b in [*self.on_the_way(), *self.ended] if b.id == number), None)

    def busy(self):
        return bool(self.line or self.started)

    def hold(self):
        """Nothing starts until `release` (the build files are being cleaned up); what is asked meanwhile waits."""
        self.held = True

    def release(self):
        self.held = False
        self.wake()

    def _before(self, build):
        """What a waiting build waits for, in order: what has the place it needs, then what stands before it. While the
        firmware is compiled on other machines the drawings wait for each other and the rest for the rest."""
        apart, draws = self.places.compiles_elsewhere(), build.by == 'drawing'
        ahead = self.line[:self.line.index(build)] if build in self.line else []
        return self._in_the_way(build) + [b for b in ahead if (b.by == 'drawing') == draws or not apart]

    def _in_the_way(self, build):
        """The builds that run and that this one waits for: one of its own profile, else those at the places it needs."""
        same = [b for b in self.started if self._apart(b, build)]
        if same:
            return same
        need = self.places.wants(build, build.needs())
        return [b for b in self.running if (self.places.of(b) & need if need is not None else self.places.of(b) - HERE)]

    @staticmethod
    def _apart(one, other):
        """Whether two builds never run at the same time, whatever is free: of one profile (the second would install over
        the first, or empty its build folder), or two drawings."""
        return bool(one.file and one.file == other.file) or one.by == other.by == 'drawing'

    def place(self, build):
        """Which turn a waiting build has: 1 is the next to run."""
        if build not in self.line:
            return 0
        return sum(other in self.line for other in self._before(build)) + 1

    # ---- what changes ----
    def drop(self, build, state='skipped', reason=None):
        """A build that waits leaves the line without running (the rest of a round that failed, a screen that went)."""
        if build in self.line:
            self.line.remove(build)
            build.reason = reason
            self._end(build, state)

    def cancel(self, number):
        """A person cancels a build (GitHub #499): one that waits leaves the line, one that runs is stopped where it is.
        Its task is cancelled, which stops ESPHome's process group (Job.stop_process) and the job on its own build server
        (ServerBuild.cancel); a build that only waits (its screen restarts and is checked) stops waiting. It ends
        `cancelled`, never `failed`: the rest of its round goes on, and the next build starts.
        Returns the build."""
        build = self.find(number)
        if build is None:
            raise ValueError(t('addon.errors.firmware.build_gone'))
        if build.state not in (WAITING, RUNNING) or build.done.is_set():
            raise ValueError(t('addon.errors.firmware.build_ended'))
        if build.cancelled:
            return build   # asked twice (a second click): it is on its way out
        build.cancelled = True
        if build in self.line:
            self.drop(build, 'cancelled')
            self.wake()
            return build
        if build.job is not None and build.job.state == 'running':
            build.job.logs.append('Cancelled.')
        if build.entered:
            build.task.cancel()
        # A build that began but whose task has not started yet sees the mark as its steps begin (_run).
        self._changed()
        return build

    def forget(self, file):
        """A profile was removed: its builds that ended are no builds of the next profile of that name."""
        kept = [build for build in self.ended if build.file != file]
        if len(kept) != len(self.ended):
            self.ended = collections.deque(kept, maxlen=self.ENDED)
            self.changed()

    def drop_screen(self, screen):
        for build in [b for b in self.line if b.screen == screen]:
            self.drop(build)

    def renamed(self, old, new):
        for build in self.on_the_way():
            if build.screen == old:
                build.screen = new

    async def step(self, data):
        """One ESPHome action of the build whose steps run here, once it has its place. True when it succeeded; a refusal
        (ValueError: a file that went, a wrong address) is the caller's. An install of the build's own profile that
        succeeds is what `installed` says."""
        build = CURRENT.get()
        await self.take(build, 'machine' if data.get('prebuilt') else need_of(data['action']))
        job = self.firmware.start(data, Seat(self, build))
        build.began(job)
        self._keep_log(build, job.logs)
        try:
            await job.task
        finally:
            # Every step's lines, in order: a build made ahead keeps its compile log as well as its upload's.
            build.logs = (build.logs + list(job.logs))[-self.LOG_LINES:]
        ok = job.state == 'success'
        if ok and data.get('action') in ('install', 'upload') and data.get('file') == build.file:
            build.installed = True
        return ok

    def say(self, build, line):
        """A line of a build that no ESPHome step writes (a drawing's, why a build goes once more): kept with it, and in
        its log on disk."""
        self._keep_log(build)
        build.logs = [*build.logs, line][-self.LOG_LINES:]
        logs = getattr(self.manager, 'build_logs', None)
        if build.log and logs is not None:
            logs.line(build.log, line)

    def _keep_log(self, build, tee=None):
        """The build's log goes to disk from its first line on (build_logs.py). `tee`: a step's log, whose lines so far and
        every one that comes are the build's."""
        logs = getattr(self.manager, 'build_logs', None)
        if logs is None:
            return
        if build.log is None:
            try:
                build.log = logs.start(build)
            except OSError as error:
                LOG.warning('Build %s: log not kept on disk (%s)', build.id, error)
                return
        if tee is not None:
            key = build.log
            for line in tee:
                logs.line(key, line)
            tee.sink = lambda line: logs.line(key, line)

    # ---- the places (build_places.py) ----
    async def take(self, build, need, tried=()):
        """Until the build has the place it needs now; one it has already stays its own."""
        places = self.places
        wanted = places.wants(build, need, tried)
        if wanted is not None and wanted <= places.of(build):
            places.leave(build, wanted)
            self.wake()
            return
        answer = places.ask(build, need, tried)
        self.wake()
        await answer

    def leave(self, build, keep=()):
        self.places.leave(build, keep)
        self.wake()

    def handoff(self, build):
        """The build gives its place up while it only waits (its screen restarts and is checked, or it waits for its turn
        to install in a round): the next build starts meanwhile. Its next step asks for a place again (`step`)."""
        self.leave(build)

    def wake(self):
        """Something came or a place came free: whoever can go on does, first the builds that started, then the line."""
        if self.places.asking or self.line:
            kept = self.places.serve()
            self._start_next(kept)
        self._changed()

    def _start_next(self, kept):
        """Starts every build of the line that can start now, in order. What the first ones wait for on this machine is
        kept from those after them."""
        for build in [] if self.held else list(self.line):
            if any(self._apart(other, build) for other in self.started):
                continue
            need = build.needs()
            if not self.places.give(build, need, kept=kept):
                kept = kept | ((self.places.wants(build, need) or set()) & HERE)
                continue
            self.line.remove(build)
            build.state, build.started = RUNNING, time.time()
            self.started.append(build)
            build.task = asyncio.get_running_loop().create_task(self._run(build))

    # ---- a build that runs ----
    async def _run(self, build):
        CURRENT.set(build)
        build.entered = True
        state = 'failed'
        try:
            # A screen's plugins file is written again first: the icons in it follow this app's fixed set.
            icons = getattr(self.manager, 'icons', None)
            if icons:
                icons.before_build(build)
            if build.cancelled:
                raise asyncio.CancelledError   # cancelled before its steps began
            if build.fresh and build.file and await self.firmware.clean_build(build.file):
                self.say(build, 'A plugin part changed: this build starts from an empty build folder.')
            state = await build.run(build) or 'success'
        except asyncio.CancelledError:
            state = 'cancelled' if build.cancelled else 'interrupted'
        except ValueError as error:
            # Refused at its turn: the profile went, an address is no longer right.
            build.reason = error.args[0] if len(error.args) == 1 else str(error)
        except Exception as error:   # a step that broke must not stop the line
            LOG.exception('Build %s of %s broke', build.id, build.file)
            build.reason = type(error).__name__
        finally:
            self.started.remove(build)
            self.places.drop(build)
            self._end(build, state if state in ENDS else 'failed')
            if state == 'failed' and build.round:
                for other in [b for b in self.line if b.round is build.round]:
                    self.drop(other)
            self.wake()
            files = getattr(self.manager, 'build_files', None)
            if files is not None and not self.started:
                # Nothing more to build: what the builds left is measured, or cleaned up when that is on (build_files.py).
                files.after_line()

    def _end(self, build, state):
        """A build ended: its outcome and log are kept, whoever waits for it is told, the page hears of it. Whatever goes
        wrong here, the build counts as ended (`done`), so nothing waits for it for ever."""
        build.state, build.finished = state, time.time()
        try:
            logs = getattr(self.manager, 'build_logs', None)
            if build.log and logs is not None:
                logs.end(build)
            self.ended.append(build)
            for end in build.ends:
                try:
                    end(build)
                except Exception:   # one that breaks leaves the others and the line going
                    LOG.exception('After build %s of %s', build.id, build.file)
        finally:
            build.done.set()
            self._changed()

    def changed(self):
        """Something the page shows of the line changed (also ESPHome's step of the build that runs: Firmware)."""
        self._changed()

    def _changed(self):
        notify = getattr(self.manager, 'notify', None)
        if notify:
            notify()
        changed = getattr(getattr(self.manager, 'ha', None), 'changed', None)
        if changed is not None:
            changed.set()

    async def idle(self):
        """Until nothing runs or waits for its screen (tests, shutdown)."""
        while self.started:
            await asyncio.wait([build.task for build in self.started])

    async def close(self):
        """The app stops: what waits is dropped, what runs is stopped (its ESPHome with it)."""
        for build in list(self.line):
            self.drop(build, 'interrupted')
        started = list(self.started)
        for build in started:
            build.task.cancel()
        await asyncio.gather(*(build.task for build in started), return_exceptions=True)
        # A build that began but whose steps never ran (its task was stopped before it started) ends with the rest.
        for build in started:
            if not build.done.is_set():
                self.started.remove(build)
                self.places.drop(build)
                self._end(build, 'interrupted')

    # ---- for the page ----
    def view(self, build):
        """A build as the page follows it. While it runs, the ESPHome step it is at (`stage`) and the memory it has."""
        out = {'id': build.id, 'by': build.by, 'file': build.file, 'screen': build.screen, 'action': build.action,
               'target': build.target, 'state': build.state, 'asked': build.asked, 'started': build.started,
               'finished': build.finished, 'phase': build.phase, 'plugins': list(build.plugins['add']), 'log': build.log,
               'prebuilt': build.prebuilt, 'draws': build.draws, 'percent': build.percent}
        if build.state == WAITING:
            out['place'] = self.place(build)
            # Who builds now: what the page says the build waits for.
            before = next(iter(self._before(build)), None)
            out['after'] = before.file if before else None
            out['after_draws'] = before.draws['name'] if before and before.draws else None
        out['waits'] = self.waits(build)
        facts = build.facts
        if build.state == RUNNING and build.stepped and build.job.state == 'running':
            # On a build server: its name and the step it is at (`remote`: bundle, send, queued, build, fetch), or the
            # reason it builds here after all (`fallback`).
            out.update({key: facts.get(key) for key in ('stage', 'memory', 'where', 'server', 'remote', 'fallback')})
        elif build.state in ENDS:
            out.update(reason=shown(build.reason) if build.reason else None, verified=build.verified, retried=build.retried,
                       **{key: facts.get(key) for key in ('memory', 'where', 'server', 'fallback', 'stage')})
        return out

    def waits(self, build):
        """The build server it waits for, when that is what it waits for: {'id', 'name', 'why'} (build_server/choice.py)."""
        if build.state not in (WAITING, RUNNING) or any(self._apart(b, build) for b in self.started if b is not build):
            return None
        found = self.places.waits(build, build.needs() if build.state == WAITING else None)
        return {'id': found[0].id, 'name': found[0].name, 'why': found[1]} if found else None

    def payload(self):
        """What runs, what waits (in order) and what ended last (newest first), without logs."""
        return [self.view(build) for build in [*self.on_the_way(), *reversed(self.ended)]]

    def log(self, number):
        """The log of one build: the lines ESPHome writes now for the one that runs, the kept ones for one that ended."""
        build = self.find(number)
        if build is None:
            raise ValueError(t('addon.errors.firmware.build_gone'))
        return {'build': self.view(build), 'logs': self.lines(build)}

    @staticmethod
    def lines(build):
        """What a build writes now, the lines of all its steps once that step ended."""
        return list(build.job.logs) if build.job is not None and build.job.state == 'running' else build.logs

    def logs(self):
        """{id: lines} of the builds that run, for the firmware answer the page asks for while something builds."""
        return {build.id: self.lines(build) for build in self.started}
