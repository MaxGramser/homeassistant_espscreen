"""The address and the API key of a screen that only Home Assistant knows (esphome_entries.py)."""
import asyncio
import logging

from aiohttp import ClientError

import esphome_entries
from home_assistant.answers import Refused

LOG = logging.getLogger('screen_manager')


class Entries:
    def boot_entries(self):
        self.esphome_entries = esphome_entries.EsphomeEntries()

    def device_of(self, screen):
        """The screen's device in Home Assistant's registry, or None."""
        device_id = (screen or {}).get('device_id')
        return next((d for d in getattr(self.ha, 'devices', None) or [] if isinstance(d, dict) and d.get('id') == device_id),
                    None) if device_id else None

    def entry_host(self, screen):
        """The address Home Assistant's ESPHome integration reaches a screen at, for a screen without the IP address
        sensor, one on Ethernet (GitHub #551); None while it is not known."""
        return self.esphome_entries.of(self.device_of(screen), 'host')

    def profile_key(self, screen):
        """A screen's API key in the YAML this app keeps for it, or None."""
        node = (screen or {}).get('node')
        profile = next((meta for meta in self.firmware.profile_names().values() if meta.get('node') == node), None) if node else None
        return (profile or {}).get('api_key') or None

    def screen_key(self, screen):
        """A screen's API key: from its YAML, else Home Assistant's own; None without either."""
        return self.profile_key(screen) or self.esphome_entries.of(self.device_of(screen), 'key')

    def entries_wanted(self):
        """What has to come from Home Assistant: {entry id: the names of it}, empty in most homes."""
        wanted = {}
        for screen in self.screens():
            names = [name for name, here in (('host', screen.get('ip')), ('key', self.profile_key(screen))) if not here]
            for entry_id in (self.device_of(screen) or {}).get('config_entries') or () if names else ():
                wanted[entry_id] = names
        return wanted

    async def entries_loop(self):
        """Keeps them known: at once when Home Assistant is there, and then every INTERVAL seconds as far as needed."""
        pause = 1
        while True:
            await asyncio.sleep(pause)
            if not self.ha.online or not self.ha.registry:
                pause = 1
                continue
            pause = esphome_entries.INTERVAL
            try:
                wanted = self.entries_wanted()
                if wanted and await self.esphome_entries.look(self.ha, wanted):
                    self.notify()
            except (ClientError, ConnectionError, TimeoutError, OSError, ValueError, Refused) as error:
                LOG.debug('The ESPHome integrations wait (%s)', type(error).__name__)
            except Exception:   # a slip in one round never ends the app
                LOG.exception('Looking at the ESPHome integrations failed this round')
