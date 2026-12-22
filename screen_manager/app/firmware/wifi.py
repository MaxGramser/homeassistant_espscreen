"""The Wi-Fi every screen takes, in the ESPHome folder's secrets.yaml: whether it is there, and put or changed on its own
lines. Stored values never go to the browser. tests/test_wifi_reuse.py."""
import re

import yaml

import atomic
from firmware.secrets_yaml import read_secrets
from i18n import t

WIFI = ('wifi_ssid', 'wifi_password')


class Wifi:
    """A trait of Firmware."""

    def wifi_status(self):
        """What secrets.yaml holds of the Wi-Fi: `state` new, invalid, missing or ready, and the keys that are `missing`."""
        path = self.root / 'secrets.yaml'
        if not path.exists():
            return {'state': 'new', 'missing': list(WIFI)}
        try:
            text = path.read_text()
            values = read_secrets(text, self.root)
            # An empty file, or one of comments only (as ESPHome's Device Builder leaves it), has no keys yet, as ESPHome
            # reads it too (#263). A document of its own, even `~` or `[]`, is not a file of secrets and stays untouched.
            if values is None and yaml.compose(text) is None:
                values = {}
        except (OSError, yaml.YAMLError, UnicodeError):
            return {'state': 'invalid'}
        if not isinstance(values, dict):
            return {'state': 'invalid'}
        missing = [key for key in WIFI if not isinstance(values.get(key), str)]
        if isinstance(values.get('wifi_ssid'), str) and not values['wifi_ssid'].strip():
            missing.append('wifi_ssid')
        return {'state': 'missing' if missing else 'ready', 'missing': missing}

    def store_wifi(self, data):
        """Put wifi_ssid and wifi_password in secrets.yaml when they are missing. Existing values and every other secret
        stay as they are."""
        wifi = self.wifi_status()
        if wifi['state'] != 'ready':
            self._write_wifi(wifi, {key: data.get(key) for key in wifi.get('missing', ())})

    def change_wifi(self, data):
        """Another network or password (app 0.4.32)."""
        self._write_wifi(self.wifi_status(), {key: data.get(key) for key in WIFI})

    def _write_wifi(self, wifi, values):
        """Each value on its key's own line, replaced in place or added at the end; every other line and comment stays. A
        file that is not valid YAML is left alone, and so is one the change would make unreadable."""
        if wifi['state'] == 'invalid':
            raise ValueError(t('addon.errors.firmware.secrets_invalid'))
        if any(not isinstance(value, str) or (key == 'wifi_ssid' and not value.strip()) for key, value in values.items()):
            raise ValueError(t('addon.errors.firmware.wifi_needed'))
        path = self.root / 'secrets.yaml'
        text = path.read_text() if path.exists() else ''
        for key, value in values.items():
            line = yaml.safe_dump({key: value}, width=4096).strip()
            text, found = re.subn(rf'(?m)^{key}\s*:.*$', lambda _, line=line: line, text, count=1)
            if not found:
                text += ('' if not text or text.endswith('\n') else '\n') + line + '\n'
        try:
            written = read_secrets(text, self.root)
        except yaml.YAMLError:
            written = None
        if not isinstance(written, dict) or any(written.get(key) != value for key, value in values.items()):
            raise ValueError(t('addon.errors.firmware.wifi_not_set'))
        # Whole or not at all: a stop during the write never leaves the Wi-Fi of every screen half written. A file that is
        # there keeps its mode; a new one is the owner's alone.
        atomic.write_text(path, text, (path.stat().st_mode & 0o777) if path.exists() else 0o600)
