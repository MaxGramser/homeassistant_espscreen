"""The days of a calendar tile and its card (docs/CALENDAR.md)."""
import logging
import time
from datetime import date, datetime, timezone

import calendar_feed

LOG = logging.getLogger('screen_manager')


class Calendars:
    async def calendar_loop(self):
        """Answer a tap on a compact calendar event (calendar_feed.detail): its whole title, place and notes."""
        while True:
            request = await self.ha.calendar_requests.get()
            try:
                await self.answer_calendar(request)
            except Exception as error:   # one screen's request never ends the app
                LOG.info('No details of a calendar event (%s)', type(error).__name__)

    async def answer_calendar(self, request):
        """One screen's tap: a calendar card of its own layout (by its place `i` and its entity), the event by its
        calendar's place on the card and its minutes from the day the screen calls today."""
        if not isinstance(request, dict):
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        layout, screen = self.layout_of(inbox), self.screen(inbox) if isinstance(inbox, str) else None
        if not layout or not screen or not screen.get('online'):
            return
        try:
            index, cal, start, end = (int(request.get(key)) for key in ('i', 'c', 's', 'e'))
            day = date.fromisoformat(str(request.get('day')))
        except (TypeError, ValueError):
            return
        tiles = layout['tiles']
        if not 0 <= index < len(tiles) or tiles[index]['entity'] != request.get('entity') or not tiles[index]['entity'].startswith('calendar.'):
            return
        tile = tiles[index]
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        fetched = await self.calendar_events(tile)
        with self.drawing(inbox, screen):
            found = calendar_feed.detail(tile, fetched, tz, day, cal, start, end)
        action = self.transport(inbox, screen)
        if not action:
            return
        message = {'v': 1, 'op': 'calendar_event', 'c': cal, 's': start, 'e': end, **(found or {'x': 1})}
        await self.send_auxiliary(inbox, message, action, request)

    def calendar_due(self, tile):
        """A calendar card's events are a few minutes old: it is sent again with fresh ones."""
        entry = self.forecasts.get(('calendar', self.calendar_key(tile)))
        return not entry or time.monotonic() - entry[0] > calendar_feed.SECONDS

    def calendar_key(self, tile):
        """What a card's events depend on: its calendars, their last change in Home Assistant (an edit or an event's
        start or end fetches again at once), how far it looks and today."""
        calendars = calendar_feed.calendars_of(tile)
        changed = tuple((self.ha.states.get(e) or {}).get('last_updated', '') for e in calendars)
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        return (tuple(calendars), changed, calendar_feed.ahead_of(tile), datetime.now(tz).date().isoformat())

    async def calendar_events(self, tile):
        """Home Assistant's events of a calendar card's calendars over its window, by calendar, a few minutes old at most."""
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        start, end = calendar_feed.window(datetime.now(tz).date(), calendar_feed.ahead_of(tile))
        calendars = calendar_feed.calendars_of(tile)
        async def fetch():
            if not hasattr(self.ha, 'events'):
                return {}
            begin = datetime.combine(start, datetime.min.time(), tzinfo=tz)
            return await self.ha.events(calendars, begin, datetime.combine(end, datetime.min.time(), tzinfo=tz))
        fetched = await self.cached(self.forecasts, ('calendar', self.calendar_key(tile)), calendar_feed.SECONDS, fetch)
        return fetched if isinstance(fetched, dict) else {}

    async def calendar_extras(self, tile, features=None, caps=None):
        """The `x.cal` of a calendar tile: Home Assistant's events of its calendars, filtered and packed for the screen.
        `features` and `caps`: the screen's hello, for compact events and the count it keeps (calendar_feed.keeps); None
        for the editor's preview, which gets every event whole."""
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        fetched = await self.calendar_events(tile)
        compact = features is not None and calendar_feed.FEATURE in features
        return calendar_feed.card(tile, fetched, self.ha.states, self.registry_index(), tz, datetime.now(tz),
                                  compact=compact, most=calendar_feed.keeps(features, caps))
