"""The bridge of a screen: the smallest firmware that takes the wide partition table, written beside the screen's own YAML
while its flash is widened and removed after (docs/FLASH_LAYOUT.md). tests/test_flash_layout.py."""
import json

import atomic
from core import REPO, ref
from firmware.profile_yaml import ProfileText, esphome_ota, profile_meta, read_yaml
from i18n import t


class Bridge:
    """A trait of Firmware."""

    def bridge(self, name):
        """Write the bridge of a profile and return its file name (app 0.4.56).

        A screen with ESPHome's own table for 4 MB of flash cannot take a firmware larger than that table's slot, and
        firmware from before 0.33.1 cannot take a new table. The bridge is the step between: the smallest firmware that
        can (packages/bridge.yaml: Wi-Fi, updates, and the code that keeps the settings), small enough for any slot.
        The updater installs it, sends the wide table, and installs the screen's own firmware over it.

        It is the screen's own name, Wi-Fi and `ota:`, word for word, and nothing else of its YAML. No `api:`, on
        purpose: Home Assistant removes the entities a device stops offering, so the bridge must not talk to it. The
        screen is simply away for the minute this takes. A profile that keeps one of those blocks somewhere else (an
        include) cannot be bridged, and says so."""
        if name.endswith(self.BRIDGE_SUFFIX) or not self.wide_slots(name):
            raise ValueError(t('addon.errors.firmware.choose_profile'))
        profile = ProfileText(self.profile(name))
        content = self._bridge_yaml(profile)
        if content is None:
            raise ValueError(t('addon.errors.firmware.profile_invalid'))
        _, path = self.sidecar(name, self.BRIDGE_SUFFIX)
        atomic.write_text(path, content)
        return path.name

    @staticmethod
    def _bridge_yaml(profile):
        """The bridge's YAML, or None when the profile's own blocks could not be taken over word for word."""
        data, meta = profile.data if isinstance(profile.data, dict) else {}, profile_meta(profile.text) or {}
        ours = esphome_ota(data)
        found = {key: profile.block(key) for key in ('substitutions', 'ota', 'wifi')}
        blocks = {key: block[0].rstrip('\n') + '\n' if block else '' for key, block in found.items()}
        if (not meta.get('node') or not isinstance(data.get('wifi'), dict) or len(ours) != 1
                or ours[0].get('allow_partition_access') is not True or not blocks['ota'] or not blocks['wifi']):
            return None
        content = f'''# ESP Screens - the bridge of {profile.path.name}: the smallest firmware that takes the wide partition table. The app
# writes this file while it widens the flash of this screen and removes it again (docs/FLASH_LAYOUT.md).
{blocks['substitutions']}esphome:
  name: {json.dumps(meta['node'])}
  friendly_name: {json.dumps(meta.get('friendly') or meta['node'], ensure_ascii=False)}

packages:
  bridge:
    url: {REPO}
    ref: {ref()}
    files: [packages/bridge.yaml]
    refresh: 0s

{blocks['ota']}{blocks['wifi']}'''
        check = read_yaml(content)
        same = (isinstance(check, dict) and not set(check) - {'substitutions', 'esphome', 'packages', 'ota', 'wifi'}
                and all(check.get(key) == data.get(key) for key in ('substitutions', 'ota', 'wifi')))
        return content if same else None

    async def drop_bridge(self, name):
        """Remove a profile's bridge and what it built."""
        path = self.root / (self.profile(name).stem + self.BRIDGE_SUFFIX)
        if path.is_file() and not path.is_symlink():
            path.unlink()
        await self.remove_build(path.name)
        self._names.pop(path.name, None)
