"""One job of the ESPHome CLI at a time: checked, prepared in the screen's own YAML, built here or on the build server, and
sent. No shell and no arbitrary commands. In the app the build line (build_queue.py) starts every job.
tests/test_build_memory.py, tests/test_build_server.py, tests/test_extended.py, tests/test_build_env.py."""
import asyncio
import logging
import os
from pathlib import Path
import re
import shutil
import signal
import time

import yaml

import build_cache
import build_memory
import build_server
import chip_revision
import prebuilt
import prebuilt_variants
from core import SHAPES, channel, ref
from firmware.profile_yaml import profile_meta, read_yaml
from firmware.secrets_yaml import secret_values
from i18n import t
from passport import fill

LOG = logging.getLogger('screen_manager')
ACTIONS = ('validate', 'build', 'install', 'download', 'widen', 'upload')
# These build nothing. 'widen' sends the partition table of the profile's last build (app 0.4.56), 'upload' the firmware
# of its last build (a build made ahead while another screen was checked, docs/BUILDS.md "Building ahead").
SENDS = ('widen', 'upload')
BUILD_SECONDS = 7200
TOO_SLOW = ' This machine may be too slow to build this screen: a build server on a faster computer can do it instead.'
DROPPED_HOTSPOT = ('{}: the Wi-Fi fallback hotspot and captive portal are left out on this board (no room in its update slot); a '
                   'screen whose Wi-Fi changed is installed again over USB.')

# A terminal's colour and line codes (ninja's "erase to the end of the line", GCC's colours), which a log has no use for.
ANSI = re.compile(r'\x1b\[[0-9;?]*[A-Za-z]')


def terminal_line(text):
    """A line of ESPHome's output as a terminal shows it (app 0.4.63): ninja writes its count again and again over one
    line, each update after a carriage return, so only the last one stands; its colour codes go."""
    parts = [part for part in ANSI.sub('', text.rstrip('\r\n')).split('\r') if part.strip()]
    return parts[-1].rstrip() if parts else ''


def makes_firmware(action):
    return action != 'validate' and action not in SENDS


def on_usb(target):
    return target.startswith('/dev/')


class Jobs:
    """A trait of Firmware."""

    @property
    def busy(self):
        return bool(self.task and not self.task.done())

    def install(self, data, prepared=None):
        """Profile plus, when a USB port is chosen, the build and flash in one go. With the target
        'download' it builds only, and the owner flashes the image from their own computer. `prepared(result)` runs
        once the profile is written and before its build is asked for: what else the first build takes (the plugins
        New screen's wizard chose) is written there.

        The target is checked before anything is written, so a refused install leaves no half-made profile behind. In
        the app the job waits its turn in the build line (`builds`, build_queue.BuildQueue.attended) and `build` is
        that build; on its own (a test) the job starts at once and `job` is ESPHome's."""
        target = data.get('target') or ''
        if target:
            if target != 'download' and (not isinstance(target, str) or target not in self.ports()):
                raise ValueError(t('addon.errors.firmware.usb_port'))
            if self.builds is None and self.busy:
                raise ValueError(t('addon.errors.firmware.busy_wait'))
            if not shutil.which('esphome'):
                raise ValueError(t('addon.errors.firmware.no_esphome'))
        result = self.create(data)
        if prepared is not None:
            prepared(result)
        if target:
            request = {'file': result['file'], 'action': 'download'} if target == 'download' else \
                {'file': result['file'], 'action': 'install', 'target': target}
            if data.get('prebuilt') is True:
                self.quick[result['file']] = data.get('edition')
            if self.builds is None:
                result['job'] = self.start(request)
            else:
                result['build'] = self.builds.view(self.builds.attended(request))
        return result

    def check(self, data):
        """What a job asks, checked without writing or starting anything: its profile, its action, ESPHome and where it
        goes. The build line (build_queue) asks before a job waits its turn, so a wrong address is said at once."""
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.firmware.choose_profile'))
        profile, action, target = self.profile(data.get('file')), data.get('action'), data.get('target') or ''
        if action not in ACTIONS:
            raise ValueError(t('addon.errors.firmware.unknown_action'))
        if not shutil.which('esphome'):
            raise ValueError(t('addon.errors.firmware.no_esphome'))
        if not isinstance(target, str) or (action == 'widen' and on_usb(target)):  # ESPHome sends a table over Wi-Fi only
            raise ValueError(t('addon.errors.firmware.host'))
        if action == 'install' or action in SENDS:
            if on_usb(target):
                if target not in self.ports():
                    raise ValueError(t('addon.errors.firmware.usb_port'))
            elif not re.fullmatch(r'[a-zA-Z0-9][a-zA-Z0-9.-]{0,252}', target):
                raise ValueError(t('addon.errors.firmware.host'))
        return profile, action, target

    def start(self, data):
        """Run one job now. Only the build line (build_queue) calls this in the app: it waits for the slot to be free."""
        if self.busy:
            raise ValueError(t('addon.errors.firmware.busy'))
        profile, action, target = self.check(data)
        notes = []
        if not profile.name.endswith(self.BRIDGE_SUFFIX):
            # ESPHome Device Builder lists the Override YAML as a device of its own (`<name>.local`, GitHub #219), and
            # deleting that one leaves the screen's YAML including a file that is gone: every build stops at "file not
            # found". An empty override, the one New screen writes, makes it build again.
            self.attempt('write the missing Override YAML of', profile.name, lambda: self.restore_override(profile.name))
            # A table goes with the build that was made, and this app wrote a bridge whole.
            if makes_firmware(action):
                notes = self.prepare(profile.name, data)
        ready_made = action in ('download', 'install') and self.takes_prebuilt(data)
        if not ready_made and makes_firmware(action):
            self.quick.pop(profile.name, None)
        self._secret_values = self.secrets_of(profile)
        if action not in SENDS:
            self.images.pop(profile.name, None)  # until this job succeeds, the old image may no longer match the profile
            self.unfetched.discard(profile.name)
        self.logs.clear()
        for note in notes:
            self.logs.append(note)
        self.job = {'file': profile.name, 'action': action, 'target': target, 'state': 'running', 'started': time.time(),
                    'prebuilt': ready_made}
        self.task = asyncio.create_task(self.run(profile, action, target))
        return dict(self.job)

    def takes_prebuilt(self, data):
        """Whether this job puts the prebuilt firmware on: what the page asked, else what was chosen for the new screen.
        Only over USB (docs/PREBUILT.md): an update over Wi-Fi cannot bring a passport."""
        target = data.get('target') or ''
        asked = data['prebuilt'] if isinstance(data.get('prebuilt'), bool) else data.get('file') in self.quick
        return asked and (data.get('action') == 'download' or on_usb(target))

    # ----- Before a build

    def prepare(self, name, data):
        """What every build writes into the screen's own YAML first, also of a screen made before the app knew of it
        (edits.py); a YAML that cannot take one of these builds as it is. What the log has to say of it."""
        # The language of Settings -> Language & region (app 0.2.90).
        if callable(self.language):
            self.attempt('write the language into', name, lambda: self.set_language(name, self.language()))
        revision = self.revision_for(name, data)
        if revision is not None:
            self.attempt('write the chip revision into', name, lambda: self.set_chip_revision(name, revision))
        # What the app's channel builds from (core.ref): the stable app's own release tag, dev for an app added from the
        # `#dev` URL. An app with no channel (a local copy, a fork) leaves it as it is.
        if channel():
            self.attempt('write the branch into', name, lambda: self.set_branch(name, ref()))
        # A board without room for the Wi-Fi fallback hotspot builds without it (app 0.4.5); on another board it says
        # which screen it is (app 0.4.63).
        dropped = self.attempt('take the Wi-Fi hotspot out of', name, lambda: self.drop_hotspot(name))
        if not dropped:
            self.attempt('rename the Wi-Fi hotspot of', name, lambda: self.rename_hotspot(name))
        # A board whose flash takes the wide table lets its table be replaced over Wi-Fi (app 0.4.56).
        self.attempt('let a partition table over Wi-Fi into', name, lambda: self.allow_table_update(name))
        # A board that brings its own Ethernet says the order of its networks itself.
        if self.board_shape(name).get('ethernet'):
            self.attempt('take the order of the networks out of the Override YAML of', name, lambda: self.drop_network_order(name))
        return [DROPPED_HOTSPOT.format(name)] if dropped else []

    def revision_for(self, name, data):
        """The silicon revision of the screen's chip (docs/CHIP_REVISIONS.md): what the installer read from the chip on
        the cable and sent with this job, else what the screen's own sensor or its Override YAML says. A port of Home
        Assistant's machine is read right before the build (read_chip), and wins over both."""
        revision = chip_revision.valid(data.get('chip_revision'))
        if revision is None and callable(self.chip_of):
            try:
                return self.chip_of(name)
            except Exception as error:  # noqa: BLE001 - the build goes on with what the YAML says
                LOG.warning('Could not tell the chip revision of %s (%s)', name, error)
        return revision

    async def read_chip(self, profile, target):
        """The chip on Home Assistant's own USB port, read before the build so the firmware fits its silicon. A chip that
        does not answer leaves the YAML as it is; the upload says more."""
        revision = await chip_revision.read_usb(target)
        if revision is not None:
            self.logs.append(f'The chip on {target} is revision v{revision // 100}.{revision % 100}.')
            self.attempt('write the chip revision into', profile.name, lambda: self.set_chip_revision(profile.name, revision))

    def secrets_of(self, profile):
        """What this job's log must not show (redact)."""
        override, secrets = self.root / (profile.stem + self.OVERRIDE_SUFFIX), self.root / 'secrets.yaml'
        texts = [profile.read_text()] + ([override.read_text()] if override.exists() and not override.is_symlink() else [])
        return secret_values(texts, secrets.read_text() if secrets.exists() else '')

    def redact(self, text):
        text = re.sub(r'\x1b\[[0-?]*[ -/]*[@-~]', '', text)
        for value in self._secret_values:
            if len(value) >= 3:
                text = text.replace(value, '[redacted]')
        return re.sub(r'(?i)((?:password|encryption.key|token|ssid)\s*[:=]\s*).+', r'\1[redacted]', text)[:1500]

    # ----- The job itself

    def _changed(self):
        """ESPHome's step or the build's memory changed: the page hears of it with the build line's next live answer."""
        if self.builds is not None:
            self.builds.changed()

    def tell(self, **facts):
        """What the page shows of the job that runs."""
        self.job.update(facts)
        self._changed()

    async def run(self, profile, action, target):
        try:
            await self.carry_out(profile, action, target)
            image = self.factory_image(profile) if makes_firmware(action) else None
            if action == 'download' and not image:
                raise RuntimeError('ESPHome built no factory image (firmware.factory.bin) to download; see the log.')
            self.job['state'] = 'success'
            self.logs.append('Succeeded: ' + action)
            if action in ('install', 'upload'):
                self.reached.came(profile.name, 'installed')
            if image and self.job.get('prebuilt') and action == 'install':
                self.drop_prebuilt(profile.name)
            elif image:
                self.images[profile.name] = image
                if action in ('build', 'download'):
                    self.unfetched.add(profile.name)
        except asyncio.CancelledError:
            self.job['state'] = 'interrupted'
            raise
        except Exception as error:
            self.job['state'] = 'failed'
            for line in list(self.logs.causes):   # again, below the warnings of the compilers that were still at work
                self.logs.append(line)
            self.logs.append(self.redact(str(error)))
        finally:
            await self.stop_process()
            self.job['finished'] = time.time()

    async def carry_out(self, profile, action, target):
        """The commands of a job one after another; RuntimeError when one fails."""
        env = self.build_env(profile)
        own = self.address_of(profile.name) if self.address_of else None
        if action == 'install' and on_usb(target) and not profile.name.endswith(self.BRIDGE_SUFFIX):
            await self.read_chip(profile, target)
        if action == 'validate':
            return await self.command(profile, 'config', ['--quiet'], [], env)
        if self.job.get('prebuilt'):
            await self.fill_prebuilt(profile)
        elif makes_firmware(action):
            await self.retire_platformio()
            # A build the server makes needs no compile cache here; one that falls back gets it then.
            if not (self.server and self.server.wanted()):
                await self.seed_cache(profile, env)
            self.tell(stage='compile')
            if not await self.compile_on_server(profile, env):
                await self.compile_here(profile)
        if action == 'install' or action in SENDS:
            # A build takes minutes, in which a screen may get another address (its cable went out, GitHub #551). One sent
            # to where it was goes to where it is; an address a person chose stays.
            if own and target == own and (now := self.address_of(profile.name)) and now != own:
                self.logs.append(f'The screen is at another address now: {now}.')
                target = self.job['target'] = now
            if on_usb(target):
                self.reached.came(profile.name, 'tried')   # a write that breaks off may still have left it on the screen
            table = ['--partition-table'] if action == 'widen' else []
            await self.command(profile, 'upload', [], ['--device', target, *self.served_file(profile, action, target)], env, table)
        return None

    async def fill_prebuilt(self, profile):
        """The prebuilt firmware of this profile's board with the screen's passport in it, where a build would have left
        its image. It holds the screen's keys and the Wi-Fi password, so it goes once it is on (drop_prebuilt)."""
        self.tell(stage='compile')
        own = read_yaml(profile.read_text())
        shape = SHAPES[(profile_meta(profile.read_text()) or {}).get('package')]
        secrets = self.named_secrets('!secret wifi_ssid !secret wifi_password')
        self.logs.append('Fetching the prebuilt firmware from GitHub; nothing is compiled here.')
        try:
            variant = prebuilt_variants.key(shape['board'], shape, own['substitutions'], self.quick.get(profile.name))
            image = await self.prebuilt.image(variant, self.data / 'prebuilt')
        except prebuilt.Unavailable as error:
            raise RuntimeError(str(error)) from None
        passport = prebuilt.passport_of(own, {'ssid': secrets['wifi_ssid'], 'password': secrets['wifi_password']},
                                        shape['orientations']['landscape']['rotation'])
        path = self.build_folder(profile.name) / self.PREBUILT
        path.parent.mkdir(parents=True, exist_ok=True)
        path.unlink(missing_ok=True)
        with path.open('xb') as file:
            os.chmod(path, 0o600)
            file.write(fill(image, passport))
        self.served[profile.name] = {'factory': path}
        self.logs.append("The firmware has this screen's name, Wi-Fi and keys.")

    async def command(self, profile, stage, before, after, env, options=()):
        """One ESPHome command that has to go well."""
        self.tell(stage=stage)
        code, _ = await self.esphome(stage, ['esphome', *before, stage, *options, str(profile), *after], env)
        if code:
            raise RuntimeError(f'ESPHome {stage} failed; see the log.')

    async def esphome(self, stage, cmd, env):
        """One ESPHome command, its output into the log line by line. (exit code, whether a line of a compile said a
        compiler was stopped for lack of memory: build_memory.killed)."""
        self.logs.append('ESPHome: ' + stage)
        killed = False
        self.process = await asyncio.create_subprocess_exec(
            *cmd, cwd=self.root, env=env, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT,
            limit=1024 * 1024, start_new_session=True)
        try:
            async with asyncio.timeout(BUILD_SECONDS):
                async for line in self.process.stdout:
                    text = self.redact(terminal_line(line.decode(errors='replace')))
                    killed = killed or (stage == 'compile' and build_memory.killed(text))
                    self.logs.append(text)
                code = await self.process.wait()
                return code, killed or (stage == 'compile' and build_memory.killed_exit(code))
        except TimeoutError:
            # A TimeoutError has no words of its own: without these the log would end in an empty line.
            raise RuntimeError(f'ESPHome {stage} took longer than {BUILD_SECONDS // 3600} hours and was stopped.'
                               + (TOO_SLOW if stage == 'compile' else '')) from None

    async def stop_process(self):
        """End ESPHome with everything it started, when a job ends before it."""
        if self.process and self.process.returncode is None:
            os.killpg(self.process.pid, signal.SIGTERM)
            try:
                await asyncio.wait_for(self.process.wait(), 10)
            except TimeoutError:
                os.killpg(self.process.pid, signal.SIGKILL)
                await self.process.wait()
        self.process = None

    # ----- The compile, here

    async def compile_here(self, profile):
        """As many compilers at once as the memory that is free takes (build_memory, app 0.4.65). The job carries the plan,
        so the editor can say why this build is slower than the machine's cores allow."""
        memory = self.memory_plan()
        self.tell(memory=memory)
        if memory['reason']:
            self.logs.append(build_memory.note(memory))
        code, killed = await self.compile_with(profile, memory['jobs'])
        if code and killed and memory['jobs'] > 1:
            # Linux stopped a compiler for lack of memory: once more with one at a time, from where it stopped (ninja keeps
            # every file that was done). The job says so, and the editor's bar goes on from there.
            memory = self.job['memory'] = {**memory, 'jobs': 1, 'reason': 'retry'}
            self.logs.append(build_memory.note(memory))
            code, killed = await self.compile_with(profile, 1)
        if code and killed:
            # One compiler alone is more than this machine has: say so in plain words, not the compiler's. With the numbers
            # when they explain it ('out'); without them when the machine said enough was free and something else ran
            # short, such as a limit on this app's own memory ('limit').
            short = memory['free_mb'] is not None and memory['free_mb'] < memory['need_mb']
            memory = self.job['memory'] = {**memory, 'reason': 'out' if short else 'limit'}
            raise RuntimeError(build_memory.note(memory))
        if code:
            raise RuntimeError('ESPHome compile failed; see the log.')

    async def compile_with(self, profile, jobs):
        return await self.esphome('compile', ['esphome', 'compile', str(profile)], self.build_env(profile, jobs))

    def memory_plan(self):
        """How many compilers this build starts with and why (build_memory.plan), from the machine's cores and the memory
        free now; the owner's own limit in the environment caps it as before."""
        limit = os.environ.get('ESPHOME_DEFAULT_COMPILE_PROCESS_LIMIT')
        return build_memory.plan(os.cpu_count() or 1, build_memory.available_mb(self.MEMINFO, self.CGROUP),
                                 int(limit) if limit and limit.isdigit() else None)

    async def retire_platformio(self):
        """PlatformIO's ESP32 toolchains and ESP-IDF, with which ESPHome built the screens before 2026.7 (app 0.2.88 and
        older), take gigabytes that no screen uses any more. They go once: before the first build with ESPHome's own
        ESP-IDF, which creates /data/idf. Anything that still needs PlatformIO downloads its own part again."""
        old = self.data / 'platformio'
        if old.is_dir() and not (self.data / 'idf').exists():
            self.logs.append('Removing PlatformIO from before ESPHome 2026.7: the screens build with ESP-IDF now.')
            await asyncio.to_thread(shutil.rmtree, old, True)

    async def seed_cache(self, profile, env):
        """The board's compile cache from GitHub before a build (build_cache, app 0.4.49); without one, or past five
        minutes of downloading, the build runs as it always did."""
        try:
            meta = profile_meta(profile.read_text())
        except (OSError, yaml.YAMLError):
            return
        board = (SHAPES.get((meta or {}).get('package')) or {}).get('board')
        if not board:
            return
        folder = Path(env.get('CCACHE_DIR') or Path(env['ESPHOME_ESP_IDF_PREFIX']) / 'ccache')
        outcome = await build_cache.seed(board, folder, self.logs.append, env)
        if outcome not in ('off', 'already here'):
            self.logs.append(f'Prebuilt compile cache: {outcome}')
            LOG.info('Prebuilt compile cache for %s (%s): %s', profile.name, board, outcome)

    async def clean_build(self, name):
        """An empty build folder for this profile's next build (BuildQueue, a build marked `fresh`): the build folder is
        this app's own (build_folder), and ESPHome makes it anew, as after its own Clean. The compile cache outside it
        stays, so the build takes minutes, not the first build's quarter of an hour."""
        profile = self.profile(name)
        self.fresh.add(profile.name)   # and the build server's folder for it (compile_on_server)
        if await self.remove_build(profile.name):
            self.logs.append('A plugin part changed: this build starts from an empty build folder.')
            LOG.info('Build folder of %s emptied for a changed plugin part', name)

    # ----- The compile, on the build server

    async def compile_on_server(self, profile, env):
        """The compile of a job on the build server when it is on (build_server/): True when its images are staged
        here, so the job goes on to its upload with them; False when the build runs here after all, with the reason in
        the log and on the job (`fallback`), so the page says why. A build that failed on the server fails the job."""
        self.served.pop(profile.name, None)
        server = self.server
        if server is None or not server.wanted():
            return False
        self.tell(where='server', server=(server.server or {}).get('name') or 'the build server', remote='bundle')

        def log(line):
            text = self.redact(terminal_line(line))
            if text:
                self.logs.append(text)
        try:
            self.served[profile.name] = await server.compile(profile, self.root, self.data, env, log,
                                                             lambda step: self.tell(remote=step), profile.name in self.fresh)
            self.fresh.discard(profile.name)
            return True
        except build_server.Failed as error:
            raise RuntimeError(str(error)) from None
        except build_server.Fallback as fallback:
            detail = f' ({self.redact(fallback.detail)})' if fallback.detail else ''
            self.logs.append(f'Build server: {build_server.FALLBACK_NOTES.get(fallback.reason, fallback.reason)}{detail} '
                             'Building here instead.')
            LOG.info('%s builds here: the build server %s (%s)', profile.name, fallback.reason, fallback.detail)
            self.tell(where='here', remote=None, fallback=fallback.reason)
            await self.seed_cache(profile, env)
            return False
