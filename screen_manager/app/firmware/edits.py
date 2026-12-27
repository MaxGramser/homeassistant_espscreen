"""What the app changes in a screen's own YAML before it builds: its language, its chip's revision, the branch it builds from,
its hotspot and its partition table. Each on its own line and only when nothing else changes (profile_yaml.ProfileText); a
YAML that cannot take one is left as it is, with a word in the log. tests/test_language_region.py,
tests/test_chip_revision.py, tests/test_dev_channel.py, tests/test_wifi_hotspot.py, tests/test_flash_layout.py."""
from copy import deepcopy
import json
import logging
import re

import yaml

import chip_revision
from core import REF, REPO, SHAPES, channel, hotspot_name, old_hotspot_name, our_ref, ref
from firmware.profile_yaml import ProfileText, esphome_ota, mapping, read_yaml

LOG = logging.getLogger('screen_manager')


class Edits:
    """A trait of Firmware."""

    def _save(self, profile):
        profile.save()
        self._names.pop(profile.path.name, None)
        return True

    # ----- Its substitutions

    def set_language(self, name, language):
        """Let the screen's next build speak `language` (app 0.2.90): the LANGUAGE line of the profile's substitutions,
        changed or added without reformatting the user's YAML. A profile that doesn't build from ESP Screens' packages is
        left alone, as is an English one without the line (English is the packages' own default). True when it changed."""
        return self._set_substitution(name, 'LANGUAGE', language, default='en', what='language')

    def set_chip_revision(self, name, revision):
        """Build the profile for the chip's silicon revision (docs/CHIP_REVISIONS.md): the CHIP_REVISION line of its
        substitutions, changed or added as the language is. True when it changed."""
        revision = chip_revision.valid(revision)
        if revision is None:
            return False
        changed = self._set_substitution(name, chip_revision.KEY, str(revision), what='chip revision')
        if changed:
            LOG.info('%s: built for chip revision v%d.%d from now on', name, revision // 100, revision % 100)
        return changed

    def chip_revision(self, name):
        """The revision a profile's own YAML builds for, or None when it has no line (the board's default builds)."""
        try:
            data = read_yaml(self.profile(name).read_text())
        except (OSError, ValueError, yaml.YAMLError):
            return None
        return chip_revision.valid(mapping(data, 'substitutions').get(chip_revision.KEY))

    def _set_substitution(self, name, key, value, default=None, what='setting'):
        """One substitution of an existing profile, changed or added. True when it changed.

        A profile that doesn't build from ESP Screens' packages is left alone, as is one that already says this, one that
        says nothing while `default` is what it would say anyway (the packages' own default needs no line), and one whose
        substitutions this can't edit safely (an !include, a {...} mapping)."""
        profile = ProfileText(self.profile(name))
        if 'homeassistant_espscreen' not in profile.text and 'packages/core.yaml' not in profile.text:
            return False
        if not isinstance(profile.data, dict):
            return False
        now = profile.data.get('substitutions', {})
        plain = isinstance(now, dict)
        if plain and (now.get(key) == value or (value == default and key not in now)):
            return False
        changed = profile.with_substitution(key, json.dumps(value)) if plain else None
        if changed is None:
            LOG.warning('%s: its substitutions are not a plain block, so its %s stays as it is', profile.path.name, what)
            return False
        if not profile.take([changed], {**profile.data, 'substitutions': {**now, key: value}}):
            LOG.warning('%s: its %s could not be written without changing more, so it stays as it is', profile.path.name, what)
            return False
        return self._save(profile)

    # ----- The branch it builds from

    def follow_release(self):
        """Every screen's YAML on what the app's channel builds from (core.ref), at the start of the app: its own release
        tag for the stable app, dev for the dev channel. A build Home Assistant's firmware update or ESPHome Device
        Builder starts then makes the firmware this app knows too. An app with no channel changes nothing. The names
        of the profiles that changed. A missing Override YAML is written again first, for the same builds (start)."""
        names = [entry['file'] for entry in self.profiles()]
        for name in names:
            self.attempt('write the missing Override YAML of', name, lambda name=name: self.restore_override(name))
        if not channel():
            return []
        return [name for name in names
                if self.attempt('write the branch into', name, lambda name=name: self.set_branch(name, ref()))]

    @staticmethod
    def attempt(what, name, change):
        """`change()` to a screen's YAML, or False with a line in the log: a build goes on with what the YAML says."""
        try:
            return change()
        except (OSError, ValueError, yaml.YAMLError) as error:
            LOG.warning('Could not %s %s (%s)', what, name, error)
            return False

    def set_branch(self, name, branch):
        """Let the screen's next build come from `branch`: core.ref(), the stable app's own release tag, or dev for the
        dev channel (docs/RELEASING.md, "Testing dev"). The `ref:` of the package from this repository, and GITHUB_REF of
        the substitutions, which the package fetches its components and fonts with. Only a `ref:` the app may move
        (core.our_ref: main, dev or one of its release tags) is changed, on its own line; another tag, a commit, another
        branch or a fork is the owner's own choice and stays, and so does the rest of the file. True when it changed."""
        if not our_ref(branch):
            return False
        profile = ProfileText(self.profile(name))
        packages = mapping(profile.data, 'packages')
        ours = [key for key, entry in packages.items() if isinstance(entry, dict) and REPO in str(entry.get('url', ''))]
        if not ours or any(not our_ref(packages[key].get('ref')) for key in ours):
            return False
        moving = [key for key in ours if packages[key]['ref'] != branch]
        line = re.compile(r'(?m)^([ \t]+ref:[ \t]*)(["\']?)(main|dev|screens-v\d+\.\d+\.\d+)\2([ \t]*(?:#.*)?)$')
        for key in moving:
            expected = deepcopy(profile.data)
            expected['packages'][key]['ref'] = branch
            text = profile.text
            if not profile.take((text[:at.start(3)] + branch + text[at.end(3):] for at in line.finditer(text)), expected):
                LOG.warning('%s: its ref could not be changed without changing more, so it builds from %s', name, packages[key]['ref'])
                return False
        if moving:
            self._save(profile)
        return self._set_substitution(name, 'GITHUB_REF', branch, default=REF, what='branch') or bool(moving)

    # ----- Its Wi-Fi hotspot

    def rename_hotspot(self, name):
        """Give the Wi-Fi fallback hotspot of a profile this app wrote before 0.4.63 its name with the screen in it
        (core.hotspot_name): "Tessera Living room" instead of "living-room Setup", so a house full of screens that lost a
        changed network shows which hotspot is which. Only the name this app wrote is replaced, on its own line. True when
        it changed."""
        profile = ProfileText(self.profile(name))
        ap, substitutions = mapping(mapping(profile.data, 'wifi'), 'ap'), mapping(profile.data, 'substitutions')
        device, friendly = substitutions.get('DEVICE_NAME'), substitutions.get('DEVICE_FRIENDLY_NAME')
        if not isinstance(device, str) or not isinstance(friendly, str) or not friendly.strip():
            return False
        old, new = old_hotspot_name(device), hotspot_name(friendly)
        if ap.get('ssid') != old or old == new:
            return False
        quoted = {name: json.dumps(name, ensure_ascii=False) for name in (old, new)}
        line = re.compile(rf'(?m)^([ \t]+ssid:[ \t]*)(?:{re.escape(quoted[old])}|{re.escape(old)}|\'{re.escape(old)}\')([ \t]*(?:#.*)?)$')
        expected, text = deepcopy(profile.data), profile.text
        expected['wifi']['ap']['ssid'] = new
        if not profile.take((text[:at.start()] + at[1] + quoted[new] + at[2] + text[at.end():] for at in line.finditer(text)), expected):
            LOG.warning('%s: its Wi-Fi hotspot could not be renamed without changing more, so it keeps its name', profile.path.name)
            return False
        return self._save(profile)

    def drop_hotspot(self, name):
        """Take the Wi-Fi fallback hotspot (`wifi: ap:`) and `captive_portal:` out of a profile whose board has no room
        for them (boards.json `hotspot`, app 0.4.5+), so its next build leaves both out as a new screen's does. ESPHome
        lays the screen's own YAML over the packages, so a package cannot remove them; this app wrote them there.

        Only a profile that builds from ESP Screens' board packages is touched, and only when both go: an `ap:` left
        without a captive portal is refused by ESPHome, a captive portal without an `ap:` does nothing. True when it
        changed."""
        if self.board_shape(name).get('hotspot', True):
            return False
        profile = ProfileText(self.profile(name))
        wifi = mapping(profile.data, 'wifi')
        if 'ap' not in wifi or 'captive_portal' not in profile.data:
            return False
        expected = {key: value for key, value in profile.data.items() if key != 'captive_portal'}
        expected['wifi'] = {key: value for key, value in wifi.items() if key != 'ap'}
        if not profile.take([profile.without_hotspot()], expected):
            LOG.warning('%s: its Wi-Fi hotspot could not be taken out without changing more, so it stays', profile.path.name)
            return False
        return self._save(profile)

    # ----- Its partition table

    def board_shape(self, name):
        """What boards.json says of the board a profile builds from; empty for one that is not ours."""
        meta = self.profile_names().get(self.profile(name).name) or {}
        return SHAPES.get(meta.get('package') or '', {})

    def wide_slots(self, name):
        """Whether this profile's board builds for the wide partition table (boards.json `wide_slots`, app 0.4.56)."""
        return bool(self.board_shape(name).get('wide_slots'))

    def allow_table_update(self, name):
        """Let the screen's next build take a partition table over Wi-Fi (app 0.4.56): `allow_partition_access: true` in
        the `platform: esphome` item of the profile's own `ota:`, as a new screen's YAML has it (core.installation_yaml).
        Only for a board whose flash takes the wide table, and only there: ESPHome's default for the option would win
        over the same line in a package.

        A profile that already says something about it, one with more than one such item, and one whose `ota:` this
        cannot edit safely are left alone; that screen then keeps the table it has. True when it changed."""
        if not self.wide_slots(name):
            return False
        profile = ProfileText(self.profile(name))
        ours = esphome_ota(profile.data)
        if len(ours) != 1 or 'allow_partition_access' in ours[0]:
            return False
        changed = profile.with_table_access()
        if changed is None:
            LOG.warning('%s: its ota block could not be read line by line, so its flash keeps the table it has', profile.path.name)
            return False
        ota = [{**item, 'allow_partition_access': True} if item is ours[0] else item for item in profile.data['ota']]
        if not profile.take([changed], {**profile.data, 'ota': ota}):
            LOG.warning('%s: its ota block could not be changed without changing more, so its flash keeps the table it has',
                        profile.path.name)
            return False
        return self._save(profile)
