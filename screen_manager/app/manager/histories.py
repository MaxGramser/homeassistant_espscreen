"""The curves of tiles and cards, read from Home Assistant's recorder in the background and kept a while
(history_card.py)."""
import asyncio
import contextlib
import logging
import time

from aiohttp import ClientError

import energy_flow
import header_bar
import history_card
import i18n
import preview_questions
from core import ENERGY_TILE
from page_layout import bar_items, FORMAT as PAGE_FORMAT

LOG = logging.getLogger('screen_manager')

# Sensor history is refreshed in a background task, never inside the sync loop.
HISTORY_SECONDS = 300


class Histories:
    def boot_histories(self):
        # (entity, hours) -> (monotonic, 24 samples); filled by history_loop, read by sync_one.
        self.histories = {}
        self.history_wake = asyncio.Event()
        # History for detail cards (firmware 0.2.51+): (entity, hours) -> (monotonic, message), and the fetches under way.
        self.card_histories, self.card_history_fetches = {}, {}

    async def card_history_loop(self):
        """Answer the history a screen asks for when a card opens, a few at a time."""
        limit = asyncio.Semaphore(3)

        async def answer(request):
            async with limit:
                try:
                    await self.answer_history(request)
                except (ClientError, ConnectionError, TimeoutError, OSError, ValueError) as error:
                    # Nothing is sent or kept: the card says it has no history and asks again.
                    LOG.info('No history for %s (%s)', request.get('entity'), type(error).__name__)
                except Exception as error:
                    LOG.warning('History for %s was not sent (%s)', request.get('entity') if isinstance(request, dict) else '?', type(error).__name__)
        while True:
            request = await self.ha.history_requests.get()
            asyncio.ensure_future(answer(request))

    async def answer_history(self, request):
        """One screen's request: an entity on its own layout, a range the card offers, a screen that takes whole messages."""
        if not isinstance(request, dict):
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        entity = request.get('entity')
        try:
            hours = int(request.get('hours'))
        except (TypeError, ValueError):
            return
        layout, screen = self.layout_of(inbox), self.screen(inbox) if isinstance(inbox, str) else None
        if hours not in history_card.RANGES or not layout or not screen or not screen.get('online'):
            return
        # A tile's own entity, or a sensor an energy card on the layout opens from its circles (app 0.4.77).
        shown = {tile['entity'] for tile in layout['tiles']}
        summed = {}
        if ENERGY_TILE in shown:
            summed = energy_flow.sums(self.energy_prefs())
            shown |= set(energy_flow.related_entities(self.energy_prefs())) | set(summed)
        # An entity in a page's top bar opens its card as its tile does (core.BAR_CARDS_FEATURE, firmware 0.56.0).
        preview = preview_questions.asking(inbox)
        record = preview.record if preview else self.store.get(inbox)
        if record and record.get('format') == PAGE_FORMAT:
            shown |= {item['entity'] for page in record['layout']['pages'] for item in bar_items(page) if item['type'] == 'entity'}
        if entity not in shown:
            return
        what = 'line' if entity in summed else history_card.kind(entity, self.ha.states.get(entity))
        action = self.transport(inbox, screen)
        if what is None or not action:
            return
        # Its words in the language of this screen's firmware (app 0.2.90).
        token = i18n.SCREEN.set(i18n.screen_context(screen))
        try:
            await self.send_auxiliary(inbox, await self.card_history(entity, hours, what), action, request)
        finally:
            i18n.SCREEN.reset(token)

    async def card_history(self, entity, hours, what):
        """The history message, from a short cache; screens asking at the same time share one fetch, per language."""
        context = i18n.SCREEN.get() or {}
        key = (entity, hours, context.get('language'), bool(context.get('legacy')))
        cached = self.card_histories.get(key)
        if cached and time.monotonic() - cached[0] < history_card.CACHE_SECONDS[hours]:
            return cached[1]
        fetch = self.card_history_fetches.get(key)
        if fetch is None:
            fetch = asyncio.ensure_future(self.build_card_history(entity, hours, what))
            self.card_history_fetches[key] = fetch
            fetch.add_done_callback(lambda _: self.card_history_fetches.pop(key, None))
        message = await asyncio.shield(fetch)
        self.card_histories[key] = (time.monotonic(), message)
        for old in [k for k, (moment, _) in self.card_histories.items() if time.monotonic() - moment > 3600]:
            del self.card_histories[old]
        return message

    async def build_card_history(self, entity, hours, what):
        """Numbers from the recorder's hourly statistics for a day or a week (the exact changes for an hour, or for an
        entity without statistics); states from their changes. A fetch that fails raises, so nothing is kept."""
        start, end = history_card.window(hours)
        tz = getattr(self.ha, 'time_zone', None)
        summed = energy_flow.sums(self.energy_prefs()).get(entity)
        if summed:
            return await self.summed_history(entity, summed, hours, start, end, tz)
        attrs = (self.ha.states.get(entity) or {}).get('attributes') or {}
        if what == 'timeline':
            return history_card.timeline(entity, hours, await self.ha.state_changes(entity, hours), start, end, tz, attrs,
                                         entry=self.registry_index().get(entity), translations=getattr(self.ha, 'state_words', None))
        entry, unit = self.registry_index().get(entity), attrs.get('unit_of_measurement') or ''
        rows = await self.ha.statistic_rows(entity, hours) if hours > 1 else []
        if rows:
            means, extreme = history_card.statistic_changes(rows, 3600)
            return history_card.line(entity, hours, means, start, end, tz, entry, unit, extreme)
        changes = [(moment, header_bar.numeric(value)) for moment, value in await self.ha.state_changes(entity, hours)]
        return history_card.line(entity, hours, changes, start, end, tz, entry, unit)

    async def summed_history(self, key, entities, hours, start, end, tz):
        """An energy source with several power sensors, as Home Assistant's "Power sources" graph shows it: their sum in
        W (power-sources-graph-data.ts), from the hourly statistics for a day or a week, from the changes for an hour."""
        scales = [energy_flow.scale(self.ha.states.get(e)) for e in entities]
        if hours > 1:
            rows = [[{**row, 'mean': row['mean'] * k} for row in await self.ha.statistic_rows(e, hours)
                     if isinstance(row.get('mean'), (int, float))] for e, k in zip(entities, scales)]
            summed = energy_flow.summed_rows(rows)
            if summed:
                means, extreme = history_card.statistic_changes(summed, 3600)
                return history_card.line(key, hours, means, start, end, tz, None, 'W', extreme)
        series = []
        for e, k in zip(entities, scales):
            changes = [(moment, header_bar.numeric(value)) for moment, value in await self.ha.state_changes(e, hours)]
            series.append([(moment, None if value is None else value * k) for moment, value in changes])
        return history_card.line(key, hours, energy_flow.summed_changes(series), start, end, tz, None, 'W')

    def history_keys(self):
        """(entity, hours) of every sensor tile on any screen."""
        return {(tile['entity'], tile.get('options', {}).get('history_hours', 24))
                for layout in self.layouts.values() for tile in layout['tiles'] if tile['entity'].startswith('sensor.')}

    async def refresh_histories(self):
        """Fetch the histories that are missing or older than HISTORY_SECONDS: one statistics request per
        window for all sensors at once, the REST history only for sensors without statistics. Changed
        values mark their entity dirty so the sync loop resends just those tiles."""
        wanted = self.history_keys()
        for key in [key for key in self.histories if key not in wanted]:
            del self.histories[key]
        now = time.monotonic()
        due = [key for key in wanted if key not in self.histories or now - self.histories[key][0] >= HISTORY_SECONDS]
        if not due:
            return
        found = {}
        if hasattr(self.ha, 'statistics'):
            for hours in sorted({hours for _, hours in due}):
                entities = {entity for entity, h in due if h == hours}
                try:
                    found.update({(entity, hours): values for entity, values in (await self.ha.statistics(entities, hours)).items()})
                except Exception as error:
                    LOG.warning('Fetching statistics failed (%s); falling back to per-sensor history', type(error).__name__)
        changed = set()
        for key in due:
            values = found.get(key)
            if values is None:
                try:
                    values = await self.ha.history(*key)
                except Exception:
                    values = []
            old = self.histories.get(key)
            self.histories[key] = (time.monotonic(), values)
            if old is None or old[1] != values:
                changed.add(key[0])
        if changed:
            dirty = getattr(self.ha, 'dirty', None)
            if dirty is not None:
                dirty.update(changed)
            self.ha.changed.set()

    async def history_loop(self):
        """Background refresh of sensor histories, so the sync loop never waits for Home Assistant's database."""
        while True:
            with contextlib.suppress(TimeoutError):
                await asyncio.wait_for(self.history_wake.wait(), 30)
            self.history_wake.clear()
            if not self.ha.online or not hasattr(self.ha, 'history'):
                continue
            try:
                await self.refresh_histories()
            except Exception as error:
                LOG.warning('Refreshing history failed (%s)', type(error).__name__)
