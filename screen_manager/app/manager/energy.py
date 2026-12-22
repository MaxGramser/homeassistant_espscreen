"""The energy card and the history of a house's use (energy_flow.py, energy_history.py, docs/ENERGY_HISTORY.md)."""
import asyncio
import logging
import time
from datetime import timezone

from aiohttp import ClientError

import energy_flow
import energy_history
import preview_questions
import tile_icons
from core import ENERGY_TILE
from home_assistant.answers import Refused

LOG = logging.getLogger('screen_manager')

# Home Assistant's Energy settings, which the energy card is drawn from (energy_flow.py): read again every five minutes,
# so a sensor added there reaches the card without a restart.
ENERGY_PREFS_SECONDS = 300


class Energy:
    def boot_energy(self):
        # When each tile of today (energy_history.TILES) last had its hours worked out.
        self.energy_tiles_at = {}

    async def energy_loop(self):
        """Answer what a screen's energy history card asks for (docs/ENERGY_HISTORY.md), a few at a time."""
        limit = asyncio.Semaphore(3)

        async def answer(request):
            async with limit:
                try:
                    await self.answer_energy(request)
                except (ClientError, ConnectionError, TimeoutError, OSError, ValueError, Refused) as error:
                    # Nothing is sent: the card says it has no data and asks again when it is opened again.
                    LOG.info('No energy history (%s)', type(error).__name__)
                except Exception as error:
                    LOG.warning('Energy history was not sent (%s)', type(error).__name__)
        while True:
            request = await self.ha.energy_requests.get()
            asyncio.ensure_future(answer(request))

    def energy_shown(self, inbox):
        """What a screen may ask the energy history of: a screen that has an energy card or an energy tile on its
        layout may ask for the house, its sources and every device of the Energy settings; any other screen only for
        the devices whose sensor is a tile of its own."""
        layout = self.layout_of(inbox) or {}
        entities = {tile.get('entity') for tile in layout.get('tiles') or []}
        house = bool(entities & ({ENERGY_TILE} | set(energy_history.TILES)))
        prefs = self.energy_prefs()
        devices = {d.get('stat_consumption') for d in prefs.get('device_consumption') or []
                   if house or entities & {d.get('stat_consumption'), d.get('stat_rate')}}
        return house, devices - {None}

    async def answer_energy(self, request):
        """One screen's question: a screen with the module that says it can draw the answer, a view its layout
        allows, one fetch of the period's statistics shared by every screen and view that asks for it soon after."""
        if not isinstance(request, dict):
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        asked = energy_history.request(request)
        screen = self.screen(inbox) if isinstance(inbox, str) else None
        sender = preview_questions.asking(inbox) or self.page_senders.get(inbox)
        if not asked or not screen or not screen.get('online'):
            return
        if energy_history.FEATURE not in (getattr(sender, 'features', None) or ()):
            return
        if hasattr(self.ha, 'request'):
            await self.load_energy_prefs()
        house, devices = self.energy_shown(inbox)
        prefs = self.energy_prefs()
        # The live energy card's circles carry a device's power sensor: its energy statistic is what the app sums.
        stat = energy_history.device_for(prefs, asked['id']) or asked['id'] if asked['id'] else ''
        if asked['view'] in ('usage', 'solar', 'storage') or (asked['view'] == 'devices' and not asked['id']):
            if not house:
                return
        elif stat not in devices:
            return
        action = self.transport(inbox, screen)
        if not action:
            return
        src = energy_history.sources(prefs)
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        w = energy_history.window(asked['span'], asked['back'], energy_history.now_utc(), tz)
        data = await self.energy_data(src, w)
        fc = None
        if asked['view'] == 'solar' and w.now_index >= 0:
            try:
                fc = await self.cached(self.forecasts, ('energy', 'solar_forecast'), 900,
                                       lambda: self.ha.request('energy/solar_forecast'))
                fc = energy_history.forecast_buckets(fc, src.forecasts, w) if fc else None
            except Exception:  # a forecast is a nicety: the bars go out without it
                fc = None
        charge = now = None
        if asked['view'] == 'storage':
            # The batteries' charge per bucket (the recorder's mean of stat_soc) and of the moment (their sensors).
            charge = await self.energy_charge(src, w)
            now = energy_history.charge_now(src, self.ha.states, power_w=energy_flow.power_w)
            now['at'] = energy_history.now_utc().timestamp()
        glyph = lambda icon: tile_icons.GLYPHS.get(icon[4:]) if isinstance(icon, str) and icon.startswith('mdi:') else None
        message = energy_history.message(asked['view'], w, src, data, glyph=glyph,
                                         icons=await self.energy_names(src),
                                         device=stat if asked['view'] == 'device' else '',
                                         group=stat if asked['view'] == 'devices' else '',
                                         page=asked['page'], per=asked['per'], fc=fc, charge=charge, now=now)
        # The answer names what was asked, so the card that asked by a power sensor knows it as its own.
        if asked['id']:
            message['id'] = asked['id']
        await self.send_auxiliary(inbox, message, action, request)

    async def energy_names(self, src):
        """The devices' labels as Home Assistant's energy cards write them (energy_history.names), with the recorder's
        names for a statistic no sensor stands behind, asked once an hour."""
        devices = {item.get('id'): item for item in getattr(self.ha, 'devices', None) or () if isinstance(item, dict)}
        metadata = {}
        missing = energy_history.unnamed_statistics(src, self.ha.states)
        if missing:
            found = await self.cached(self.forecasts, ('energy', 'metadata', tuple(missing)), 3600,
                                      lambda: self.ha.request('recorder/get_statistics_metadata', statistic_ids=missing))
            metadata = {item.get('statistic_id'): item for item in found or [] if isinstance(item, dict)}
        return energy_history.names(src, self.ha.states, self.registry_index(), devices, metadata)

    def power_labels(self):
        """The energy card's devices by power sensor, named as Home Assistant's live view names them
        (computeEnergyDeviceLabels for stat_rate, energy_history.labels)."""
        devices = {item.get('id'): item for item in getattr(self.ha, 'devices', None) or () if isinstance(item, dict)}
        rates = [(d.get('stat_rate'), d.get('name')) for d in self.energy_prefs().get('device_consumption') or []
                 if isinstance(d, dict) and d.get('stat_rate')]
        return energy_history.labels(rates, self.ha.states, self.registry_index(), devices)

    async def energy_data(self, src, w):
        """The changes of every statistic of the Energy settings in a period, from a short cache: the period that
        holds now is fetched again after two minutes, an older one after half an hour."""
        ids = src.ids()
        key = ('energy', w.span, w.starts[0], tuple(ids))
        ttl = energy_history.CACHE_SECONDS[w.now_index >= 0]
        cached = self.card_histories.get(key)
        if cached and time.monotonic() - cached[0] < ttl:
            return cached[1]
        fetch = self.card_history_fetches.get(key)
        if fetch is None:
            fetch = asyncio.ensure_future(energy_history.fetch(self.ha, ids, w))
            self.card_history_fetches[key] = fetch
            fetch.add_done_callback(lambda _: self.card_history_fetches.pop(key, None))
        data = await asyncio.shield(fetch)
        self.card_histories[key] = (time.monotonic(), data)
        return data

    async def energy_charge(self, src, w):
        """The batteries' charge per bucket of a period (energy_history.fetch_charge), kept as the energy is."""
        ids = tuple(b.soc for b in src.batteries if b.soc)
        if not ids or w.span == 'year':
            return {}
        key = ('energy-charge', w.span, w.starts[0], ids)
        cached = self.card_histories.get(key)
        if cached and time.monotonic() - cached[0] < energy_history.CACHE_SECONDS[w.now_index >= 0]:
            return cached[1]
        try:
            data = await energy_history.fetch_charge(self.ha, src, w)
        except Exception:  # noqa: BLE001 - the bars go out without the line
            data = {}
        self.card_histories[key] = (time.monotonic(), data)
        return data

    async def load_energy_prefs(self):
        """Home Assistant's Energy settings, read again after ENERGY_PREFS_SECONDS (energy/get_prefs)."""
        async def prefs():
            try:
                return await self.ha.request('energy/get_prefs')
            except Refused:
                return {}  # no Energy settings yet: the card says where to add them
        await self.cached(self.forecasts, 'energy/get_prefs', ENERGY_PREFS_SECONDS, prefs)
        # Home Assistant away is no answer: asked again with the next message rather than in five minutes.
        if not isinstance(self.forecasts['energy/get_prefs'][1], dict):
            self.forecasts.pop('energy/get_prefs', None)

    def energy_prefs(self):
        """Home Assistant's Energy settings as last read (energy/get_prefs), {} before the first answer."""
        entry = self.forecasts.get('energy/get_prefs')
        return entry[1] if entry and isinstance(entry[1], dict) else {}

    async def energy_today(self, entity):
        """Today's hours of the house's use (screen.energy_today) or its solar (screen.solar_today), as the energy
        history's day of today; an empty day where Home Assistant does not answer."""
        self.energy_tiles_at[entity] = time.monotonic()
        view = 'solar' if entity == 'screen.solar_today' else 'usage'
        if hasattr(self.ha, 'request'):
            await self.load_energy_prefs()
        src = energy_history.sources(self.energy_prefs())
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        w = energy_history.window('day', 0, energy_history.now_utc(), tz)
        try:
            data = await self.energy_data(src, w) if hasattr(self.ha, 'request') else {}
        except (ClientError, ConnectionError, TimeoutError, OSError, ValueError, Refused):
            data = {}
        fc = None
        if view == 'solar' and src.forecasts and hasattr(self.ha, 'request'):
            try:
                raw = await self.cached(self.forecasts, ('energy', 'solar_forecast'), 900, lambda: self.ha.request('energy/solar_forecast'))
                fc = energy_history.forecast_buckets(raw, src.forecasts, w) if raw else None
            except Exception:  # a forecast is a nicety
                fc = None
        return energy_history.tile(energy_history.message(view, w, src, data, fc=fc))

    def energy_due(self, tile):
        """A tile of today is sent again with fresh hours every few minutes."""
        return time.monotonic() - self.energy_tiles_at.get(tile['entity'], 0.0) > energy_history.TILE_SECONDS
