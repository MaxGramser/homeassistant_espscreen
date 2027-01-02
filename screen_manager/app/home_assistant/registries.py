"""What Home Assistant has: its registries, what an entity can do, and its integrations with the flows that add and
remove them."""
import asyncio

from aiohttp import ClientTimeout

import ha_catalogue
import ha_pairing
from home_assistant.answers import Refused
from i18n import t


class Registries:
    def boot_registries(self):
        self.registry, self.devices, self.areas, self.floors = [], [], [], []
        self.registry_changed = asyncio.Event()
        # A repair issue came or went (app 0.4.73): one may say Home Assistant ignored a screen's tap (ha_pairing.py).
        self.issues_changed = asyncio.Event()
        self._platforms_source, self._platforms = None, {}

    async def registries(self):
        self.registry, self.devices, self.areas = await asyncio.gather(
            self.request('config/entity_registry/list'), self.request('config/device_registry/list'), self.request('config/area_registry/list'))
        # The floors, in Home Assistant's order (a vacuum card groups its rooms by them, as Home Assistant's own view does).
        try:
            self.floors = await self.request('config/floor_registry/list') or []
        except Exception:  # noqa: BLE001 - a Home Assistant without floors: the rooms stand in one group
            self.floors = []

    async def actions_blocked(self):
        """The devices that may not perform Home Assistant actions (app 0.4.63): the ESPHome integration keeps that off
        until someone turns on "Allow the device to perform Home Assistant actions", ignores the screen's taps meanwhile,
        and raises its own repair issue, service_calls_not_enabled-<the device's MAC>, at the first one it ignores. The
        editor shows the fix for those screens. Empty when Home Assistant does not say (an older one, no admin)."""
        try:
            data = await self.request('repairs/list_issues')
        except Exception:  # noqa: BLE001 - a missing answer only hides a hint
            return set()
        macs = {str(issue.get('issue_id', ''))[len('service_calls_not_enabled-'):].lower()
                for issue in (data or {}).get('issues', []) if isinstance(issue, dict) and issue.get('domain') == 'esphome'
                and str(issue.get('issue_id', '')).startswith('service_calls_not_enabled-')}
        return {device.get('id') for device in self.devices or [] if isinstance(device, dict)
                and any(isinstance(link, (list, tuple)) and len(link) == 2 and link[0] == 'mac' and str(link[1]).lower() in macs
                        for link in device.get('connections') or [])}

    def platform_of(self, entity_id):
        """The integration behind an entity, from the entity registry (an action can be meant for one integration)."""
        registry = self.registry
        if self._platforms_source is not registry:
            self._platforms_source = registry
            self._platforms = {item.get('entity_id'): item.get('platform') for item in registry if isinstance(item, dict)}
        return self._platforms.get(entity_id)

    async def capabilities(self, entity_id):
        """What the editor may offer for one entity (ha_catalogue.capabilities), or None while Home Assistant can't say."""
        actions = await self.entity_actions(entity_id)
        if actions is None:
            return None
        state = self.states.get(entity_id)
        return ha_catalogue.capabilities(entity_id, actions, self.widen(entity_id, state) if self.widen else state, self.services)

    async def esphome_entries(self):
        """Home Assistant's ESPHome integrations, by their entry id: the entry behind each screen."""
        entries = await self.request('config_entries/get', domain='esphome')
        return {entry['entry_id']: entry for entry in entries or [] if isinstance(entry, dict) and entry.get('entry_id')}

    async def entry_diagnostics(self, entry_id):
        """What Home Assistant's Download diagnostics gives of one integration, its secrets left out by Home Assistant.
        Over REST with the same token; the websocket has no command for it. Refused without one, such as for an
        integration that is not loaded."""
        async with self.session.get(f'{self.base}/diagnostics/config_entry/{entry_id}',
                                    headers={'Authorization': 'Bearer ' + self.token},
                                    timeout=ClientTimeout(total=20)) as response:
            if response.status != 200:
                raise Refused(code=str(response.status))
            return await response.json()

    async def reload_entry(self, entry_id):
        """Load one integration again, as its Reload in Home Assistant's menu does: an ESPHome screen connects anew."""
        await self.call_service('homeassistant', 'reload_config_entry', {'entry_id': entry_id})

    async def flows(self):
        """The config flows Home Assistant has under way, the devices under "Discovered" among them."""
        return [flow for flow in await self.request('config_entries/flow/progress') or [] if isinstance(flow, dict)]

    async def discovered_esphome(self):
        """The nodes of the ESPHome devices Home Assistant found on the network and has not paired yet (app 0.4.32): a
        screen that was just flashed shows up here once it is on the Wi-Fi, so New screen can say it arrived, or that it
        did not. By node, not by the title Home Assistant gives the device (app 0.4.73, ha_pairing.discovered_node)."""
        return {node for node in map(ha_pairing.discovered_node, await self.flows()) if node}

    async def flow(self, method, path, data=None):
        """One step of a config flow or an options flow, the way Home Assistant's own dialogs take it (app 0.4.73):
        `flow/<id>` answers a step of a discovered device, `options/flow` opens an integration's Configure dialog and
        `options/flow/<id>` answers it. Over REST with the same token; the websocket has no command for these, and
        Home Assistant lets only an administrator take them."""
        async with self.session.request(method.upper(), f'{self.base}/config/config_entries/{path}',
                                        headers={'Authorization': 'Bearer ' + self.token}, json=data,
                                        timeout=ClientTimeout(total=60)) as response:
            if response.status in (401, 403):
                raise Refused(t('addon.errors.allow_actions.not_allowed'))
            response.raise_for_status()
            answer = await response.json(content_type=None)
        return answer if isinstance(answer, dict) else {}

    async def delete_config_entry(self, entry_id):
        """Remove one integration with its device and its entities, the way Home Assistant's own Delete does
        (app 0.2.112). ESPHome answers `supports_remove_device: false`: one node is one entry, so the entry
        goes, not the device. Over REST with the same token; the websocket has no command for it."""
        async with self.session.delete(f'{self.base}/config/config_entries/entry/{entry_id}',
                                       headers={'Authorization': 'Bearer ' + self.token},
                                       timeout=ClientTimeout(total=60)) as response:
            if response.status in (401, 403):
                raise Refused(t('addon.errors.remove.not_allowed'))
            if response.status == 404:
                raise ValueError(t('addon.errors.remove.gone'))
            response.raise_for_status()
            answer = await response.json(content_type=None)
        return bool(isinstance(answer, dict) and answer.get('require_restart'))
