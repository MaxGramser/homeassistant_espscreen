"""The screens' own YAML files in the ESPHome folder: which there are, what each says, and making and removing one.
tests/test_known_board.py, tests/test_updates.py, tests/test_remove_screen.py, tests/test_firmware_download.py."""
import asyncio
import io
import logging
import os
import re
import shutil
import time
import zipfile

import yaml

import atomic
from core import SHAPES, installation_yaml
from firmware.profile_yaml import esphome_ota, profile_meta, read_yaml
from firmware.secrets_yaml import read_secrets
from i18n import t

LOG = logging.getLogger('screen_manager')
# ESPHome's own port for an update over Wi-Fi.
OTA_PORT = 3232


class Profiles:
    """A trait of Firmware."""

    def profiles(self):
        # The folder's own time changes as a file comes or goes, so its listing is read again only then: the list of
        # screens asks for it once for every screen.
        try:
            stamp = (self.root, self.root.stat().st_mtime_ns)
        except OSError:
            return []
        if self._listed is None or self._listed[0] != stamp:
            self._listed = (stamp, [p.name for p in sorted(self.root.glob('*.yaml'))
                                    if p.name != 'secrets.yaml' and not p.name.endswith((self.OVERRIDE_SUFFIX, self.BRIDGE_SUFFIX, self.PLUGINS_SUFFIX, self.BOARD_SUFFIX))
                                    and p.is_file() and not p.is_symlink()])
        return [{'file': name} for name in self._listed[1]]

    def profile_names(self):
        """{file: {'node': esphome name, 'friendly': friendly name}} for every readable profile.

        Parsing is cached per file on inode, mtime and size, so a request only pays for changed
        profiles. The dict is rebuilt from the current directory listing, so deleted files drop out.
        """
        found, cache = {}, {}
        for entry in self.profiles():
            path = self.root / entry['file']
            try:
                st = path.stat()
                key = (st.st_ino, st.st_mtime_ns, st.st_size)
                cached = self._names.get(entry['file'])
                if cached and cached[0] == key:
                    meta = cached[1]
                else:
                    meta = profile_meta(path.read_text())
            except (OSError, yaml.YAMLError, UnicodeError):
                continue
            cache[entry['file']] = (key, meta)
            if meta:
                found[entry['file']] = meta
        self._names = cache
        return found

    def profile(self, name):
        # A screen's own YAML, or the bridge this app wrote beside it (BRIDGE_SUFFIX).
        if not isinstance(name,str) or not re.fullmatch(r'[a-zA-Z0-9_-]+(\.bridge)?\.yaml', name):
            raise ValueError(t('addon.errors.firmware.choose_profile'))
        p = self.root / name
        if p.is_symlink() or p.resolve().parent != self.root or not p.is_file():
            raise ValueError(t('addon.errors.firmware.profile_missing'))
        return p

    def sidecar(self, name, suffix):
        """(a screen's YAML, the file of this app beside it), which never is a symbolic link."""
        profile = self.profile(name)
        path = self.root / (profile.stem + suffix)
        if path.is_symlink():
            raise ValueError(t('addon.errors.firmware.override_symlink'))
        return profile, path

    def ota_port(self, name):
        """The port a profile's screen takes updates on: its own `ota:` item's, or ESPHome's."""
        try:
            data = read_yaml(self.profile(name).read_text())
        except (OSError, yaml.YAMLError, UnicodeError):
            return OTA_PORT
        return next((item['port'] for item in esphome_ota(data) if type(item.get('port')) is int), OTA_PORT)

    # ----- Making and removing one

    def create(self, data):
        """Write the device profile, its empty local override, and any missing wifi secrets."""
        content = installation_yaml(data)
        self.root.mkdir(parents=True, exist_ok=True)
        profile = self.root / (data['name'] + '.yaml')
        override = self.root / (data['name'] + self.OVERRIDE_SUFFIX)
        if profile.exists() or profile.is_symlink():
            raise ValueError(t('addon.errors.firmware.name_exists'))
        if override.exists() or override.is_symlink():
            raise ValueError(t('addon.errors.firmware.override_exists'))
        # Its board file first, for a board someone added: its text is known before anything is written.
        board = self.own_board(data['board']) if self.own_board and 'own' in SHAPES.get(data['board'], {}) else None
        self.store_wifi(data)
        if board is not None:
            atomic.write_text(self.root / (data['name'] + self.BOARD_SUFFIX), board)
        for path, text, taken in ((profile, content, 'name_exists'), (override, '{}\n', 'override_exists')):
            try:
                with path.open('x') as file:
                    os.chmod(path, 0o600)
                    file.write(text)
            except FileExistsError:
                raise ValueError(t(f'addon.errors.firmware.{taken}'))
        self.reached.made(profile.name)
        # The key is what Home Assistant asks for when pairing; the page shows it once.
        return {'file': profile.name, 'node': data['name'], 'api_key': read_yaml(content)['api']['encryption']['key']}

    async def delete_profile(self, name):
        """Everything New screen wrote for one screen: its YAML, its local override and its build folder.

        The mirror of `create` (app 0.2.112). `profile` refuses a name that is a symbolic link or points
        outside the ESPHome folder, so only this app's own files go. A profile with a build on its way keeps it: that
        build would otherwise compile a file that is no longer there. Builds of other profiles go on (on its own, without
        the build line, any job that runs keeps every profile)."""
        building = self.busy if self.builds is None else self.builds.on_the_way(file=name)
        if building:
            raise ValueError(t('addon.errors.firmware.busy_wait'))
        profile = self.profile(name)
        removed = [profile.name]
        profile.unlink()
        for suffix in (self.OVERRIDE_SUFFIX, self.PLUGINS_SUFFIX, self.BOARD_SUFFIX):
            sidecar = self.root / (profile.stem + suffix)
            if sidecar.is_file() and not sidecar.is_symlink():
                sidecar.unlink()
                removed.append(sidecar.name)
        if await self.remove_build(profile.name):
            removed.append(f'build/{profile.stem}')
        self._names.pop(profile.name, None)
        self.images.pop(profile.name, None)
        self.unfetched.discard(profile.name)
        self.quick.pop(profile.name, None)
        self.reached.forget(profile.name)
        if self.builds is not None:
            self.builds.forget(profile.name)   # what it built is gone: a new screen of this name starts without it
        LOG.info('Removed the profile %s and what it built', profile.name)
        return removed

    def build_folder(self, name):
        """A profile's build folder, this app's own (/data/build/<profile>, build_env): nothing in the ESPHome folder
        depends on it."""
        return self.data / 'build' / name.removesuffix('.yaml')

    async def remove_build(self, name):
        """Take a profile's build folder away, off the loop: a big one would hold the screens up. True when there was one."""
        build = self.build_folder(name)
        if not build.is_dir() or build.is_symlink():
            return False
        await asyncio.to_thread(shutil.rmtree, build, True)
        return True

    # ----- To build it somewhere else

    def files(self, name):
        """A screen's files to build it with ESPHome on your own computer, as a zip: its YAML as this app keeps it,
        its Override YAML, and a secrets.yaml with only the secrets the two name (normally the Wi-Fi), never the rest
        of Home Assistant's shared secrets file. Like the YAML itself, it holds the screen's keys and the Wi-Fi
        password, so it is handed out over ingress only, as the factory image is."""
        profile, override = self.sidecar(name, self.OVERRIDE_SUFFIX)
        files = {profile.name: profile.read_text(), override.name: override.read_text() if override.exists() else '{}\n'}
        secrets = self.named_secrets('\n'.join(files.values()))
        for beside in (self.root / (profile.stem + suffix) for suffix in (self.PLUGINS_SUFFIX, self.BOARD_SUFFIX)):
            if beside.is_file() and not beside.is_symlink():
                files[beside.name] = beside.read_text()
        files['secrets.yaml'] = yaml.safe_dump(secrets, width=4096, allow_unicode=True) if secrets else '{}\n'
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, 'w', zipfile.ZIP_DEFLATED) as bundle:
            for file, content in files.items():
                entry = zipfile.ZipInfo(f'{profile.stem}/{file}', date_time=time.localtime()[:6])
                entry.compress_type = zipfile.ZIP_DEFLATED
                entry.external_attr = 0o600 << 16
                bundle.writestr(entry, content)
        return buffer.getvalue(), f'{profile.stem}.zip'

    def named_secrets(self, text):
        """The secrets a YAML text names, from secrets.yaml."""
        wanted = sorted(set(re.findall(r'!secret\s+([A-Za-z0-9_]+)', text)))
        path = self.root / 'secrets.yaml'
        if not wanted or not path.is_file() or path.is_symlink():
            return {}
        try:
            values = read_secrets(path.read_text(), self.root)
        except (OSError, yaml.YAMLError, UnicodeError):
            return {}
        return {key: values[key] for key in wanted if key in values} if isinstance(values, dict) else {}
