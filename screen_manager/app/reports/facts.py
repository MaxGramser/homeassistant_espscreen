"""What the app, the screen's YAML and Home Assistant know of a screen, for its report. tests/test_reports.py"""
import contextlib
import logging
import os
import re

from aiohttp import ClientTimeout

import core

LOG = logging.getLogger('screen_manager')

# The firmware's own sensors a report holds, by their name in lower case (Reports._device_sensors).
SENSORS = ('heap free', 'heap fragmentation', 'heap largest block', 'heap minimum free', 'psram free', 'psram largest block',
           'wifi signal', 'last boot', 'uptime', 'node status', 'screen firmware', 'screen board', 'screen chip', 'screen flash', 'screen layout',
           'wi-fi co-processor', 'loop stack free')


def heard(state):
    return state not in (None, '', 'unknown', 'unavailable')


class Facts:
    """What Reports reads beside the logs. A fact that cannot be read is None: a report is made anyway."""

    @staticmethod
    def board_row(board):
        """The row of boards.json for a board key (core.SHAPES is keyed by entry file; each row names its `board`)."""
        return next((row for row in core.SHAPES.values() if isinstance(row, dict) and row.get('board') == board), None)

    def chip_of(self, board):
        row = self.board_row(board)
        return str(row.get('chip')).lower().replace('-', '') if row and row.get('chip') else None

    def installed_plugins(self, inbox):
        try:
            store = getattr(self.manager.plugins, 'store', None)
            return [{'id': r.get('id'), 'version': r.get('version'), 'ref': r.get('ref'), 'state': r.get('state'), 'source': r.get('source')}
                    for r in (store.of(inbox) if store is not None else []) if isinstance(r, dict)]
        except Exception:  # noqa: BLE001
            return None

    def device_sensors(self, screen):
        """The firmware's own diagnostic sensors of this screen as Home Assistant has them now: heap, PSRAM, Wi-Fi
        signal, last boot, uptime, the loop task's lowest free stack, and on an ESP32-P4 the firmware of its Wi-Fi
        co-processor (wifi_chip.h). The measuring ones are off in Home Assistant unless someone wants them
        (debug_sensors.py); the report's read of the screen fills those in (collect)."""
        device = screen.get('device_id')
        out = {}
        for item in getattr(self.manager.ha, 'registry', []) or []:
            if not isinstance(item, dict) or item.get('device_id') != device:
                continue
            name = str(item.get('original_name') or '').lower()
            if name in SENSORS:
                state = (self.manager.ha.states.get(item['entity_id']) or {})
                out[name] = state.get('state')
        return out

    def ref_of(self, profile):
        """The branch or tag the screen's YAML builds its package from (`ref:` of the package, or GITHUB_REF)."""
        if not profile:
            return None
        with contextlib.suppress(OSError):
            text = (self.manager.firmware.root / profile).read_text()
            m = re.search(r'^\s*ref:\s*["\']?([\w./-]+)', text, re.M) or re.search(r'GITHUB_REF:\s*["\']?([\w./-]+)', text)
            return m.group(1) if m else None
        return None

    def needs_key(self, profile):
        with contextlib.suppress(OSError):
            return 'encryption' in (self.manager.firmware.root / profile).read_text()
        return False

    def api_key(self, profile):
        """The screen's API encryption key: inline in its YAML, or from secrets.yaml when it is a !secret."""
        try:
            text = (self.manager.firmware.root / profile).read_text()
        except OSError:
            return None
        m = re.search(r'encryption:\s*\n\s*key:\s*(.+)', text)
        if not m:
            return None
        value = m.group(1).strip().strip('"\'')
        if value.startswith('!secret'):
            name = value[len('!secret'):].strip()
            try:
                import firmware
                root = self.manager.firmware.root
                secrets_data = firmware.read_secrets((root / 'secrets.yaml').read_text(), root) or {}
                value = secrets_data.get(name)
            except Exception:  # noqa: BLE001
                return None
        return value if isinstance(value, str) and value else None

    async def supervisor_info(self):
        token = os.environ.get('SUPERVISOR_TOKEN', '')
        session = getattr(self.manager.ha, 'session', None)
        if not token or session is None:
            return {}
        try:
            async with session.get('http://supervisor/info', headers={'Authorization': f'Bearer {token}'},
                                   timeout=ClientTimeout(total=10)) as response:
                if response.status != 200:
                    return {}
                data = (await response.json()).get('data') or {}
                return {k: data.get(k) for k in ('homeassistant', 'supervisor', 'hassos', 'machine', 'arch', 'channel') if data.get(k)}
        except Exception:  # noqa: BLE001
            return {}

    async def entry_of(self, screen):
        """The screen's ESPHome config entry in Home Assistant (its title heads every log line about the screen), or None."""
        ha = self.manager.ha
        try:
            entries = await ha.request('config_entries/get', domain='esphome')
        except Exception:  # noqa: BLE001
            return None
        device = next((d for d in getattr(ha, 'devices', []) or [] if isinstance(d, dict) and d.get('id') == screen.get('device_id')), {})
        entry_ids = set(device.get('config_entries') or [])
        names = {str(n).lower() for n in (screen.get('device'), screen.get('name'), screen.get('node')) if n}
        return next((e for e in entries or [] if isinstance(e, dict) and e.get('entry_id') in entry_ids), None) \
            or next((e for e in entries or [] if isinstance(e, dict) and str(e.get('title', '')).lower() in names), None)

    def mac_of(self, screen):
        device = next((d for d in getattr(self.manager.ha, 'devices', []) or [] if isinstance(d, dict) and d.get('id') == screen.get('device_id')), {})
        for kind, value in device.get('connections') or []:
            if kind == 'mac' and isinstance(value, str):
                return value
        return None

    async def diagnostics(self, screen, full, entry=None):
        """Home Assistant's own diagnostics of the screen's ESPHome entry (what Download diagnostics gives), shortened to
        what is about the device unless the report is a full one."""
        ha = self.manager.ha
        session, base, token = getattr(ha, 'session', None), getattr(ha, 'base', None), getattr(ha, 'token', None)
        if session is None or not base or not token:
            return None
        entry = entry or await self.entry_of(screen)
        if entry is None:
            return None
        try:
            async with session.get(f"{base}/diagnostics/config_entry/{entry['entry_id']}", headers={'Authorization': f'Bearer {token}'},
                                   timeout=ClientTimeout(total=20)) as response:
                if response.status != 200:
                    LOG.info('Home Assistant gave no diagnostics for the report (%s)', response.status)
                    return None
                data = await response.json()
        except Exception as error:  # noqa: BLE001
            LOG.info('Reading the diagnostics for the report failed (%s)', type(error).__name__)
            return None
        if not isinstance(data, dict):
            return None
        if not full:
            inner = data.get('data')
            if isinstance(inner, dict) and isinstance(inner.get('storage_data'), dict):
                storage = inner['storage_data']
                inner['storage_data'] = {k: v for k, v in storage.items() if k in ('device_info', 'api_version')}
        return data
