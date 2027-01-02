"""What only Home Assistant knows of a screen's ESPHome integration: the address it reaches the screen at, and the API key.

Most screens need neither: a screen says its own IP address, and its key stands in the YAML this app keeps. The address is
for one without the Wi-Fi sensor, such as a screen on Ethernet (GitHub #551); the key is for one whose YAML is not here.

Both are asked of Home Assistant itself, never read from its `.storage`, which is its own and may change with any version:
- the address from the integration's diagnostics (what Download diagnostics gives), which hides the key and the password
  but not the host;
- the key with `esphome/get_encryption_key`, for an administrator, in Home Assistant 2025.12 and newer. An older one
  refuses, and there is no key then.

The code that uses them cannot wait for an answer, so they are kept here, in memory only, and asked again when Home
Assistant changed the integration or the connection is a new one. The key goes into no log line, answer or report. tests/test_esphome_entries.py."""
import logging
import re
import time

from aiohttp import ClientError

from home_assistant.answers import Refused

LOG = logging.getLogger('screen_manager')
INTERVAL = 30
# How long a refusal counts: an older Home Assistant keeps refusing, one that was just loading the integration does not.
REFUSED_SECONDS = 600
HOST = re.compile(r'[a-zA-Z0-9][a-zA-Z0-9.:-]{0,252}')


def host_in(diagnostics):
    """The host in an ESPHome integration's diagnostics, or None when there is none that reads as an address."""
    found = diagnostics
    for key in ('data', 'config', 'data', 'host'):
        found = found.get(key) if isinstance(found, dict) else None
    return found.strip() if isinstance(found, str) and HOST.fullmatch(found.strip()) else None


async def read_host(ha, entry_id):
    return host_in(await ha.entry_diagnostics(entry_id))


async def read_key(ha, entry_id):
    answer = await ha.request('esphome/get_encryption_key', entry_id=entry_id)
    key = answer.get('encryption_key') if isinstance(answer, dict) else None
    return key if isinstance(key, str) and key else None


READERS = {'host': read_host, 'key': read_key}


class EsphomeEntries:
    def __init__(self):
        self.known = {}   # entry id -> {'host' or 'key': (the stamp it was read at, the value or None)}
        self.refused = {}  # (entry id, name) -> (the stamp it was refused at, until when it is not asked again)

    def of(self, device, what):
        """The `host` or the `key` of a device's ESPHome integration, or None while it is not known."""
        for entry_id in (device or {}).get('config_entries') or ():
            _, value = self.known.get(entry_id, {}).get(what, (None, None))
            if value:
                return value
        return None

    async def look(self, ha, wanted):
        """Read what is `wanted` ({entry id: names of READERS}) and not known as it is now. True when a value changed.

        A wanted entry of another integration is passed over, and one that is not loaded, such as one someone disabled,
        waits until it is: Home Assistant has no diagnostics of it. What was known stays meanwhile, and while Home
        Assistant does not answer."""
        entries = await ha.esphome_entries()
        self.known = {entry_id: facts for entry_id, facts in self.known.items() if entry_id in entries}
        changed = False
        for entry_id, names in wanted.items():
            entry = entries.get(entry_id)
            if entry is None or entry.get('state') != 'loaded':
                for name in names:
                    self.refused.pop((entry_id, name), None)
                continue
            stamp = (ha.connection, entry.get('modified_at'))
            facts = self.known.setdefault(entry_id, {})
            for name in names:
                read_at, before = facts.get(name, (None, None))
                refused_at, until = self.refused.get((entry_id, name), (None, 0))
                if read_at == stamp or (refused_at == stamp and time.monotonic() < until):
                    continue
                try:
                    value = await READERS[name](ha, entry_id)
                except Refused as error:
                    if refused_at != stamp:
                        LOG.info('Home Assistant does not give the %s of an ESPHome integration (%s)', name, error.code or 'refused')
                    self.refused[entry_id, name] = (stamp, time.monotonic() + REFUSED_SECONDS)
                    continue
                except (ClientError, ConnectionError, TimeoutError, ValueError) as error:
                    LOG.debug('Reading the %s of an ESPHome integration waits (%s)', name, type(error).__name__)
                    continue
                facts[name] = (stamp, value)
                changed = changed or value != before
        return changed
