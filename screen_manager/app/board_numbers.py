"""Likes, stars and homes of the community's boards (docs/OWN_BOARDS.md, "What people think of a board"), by the rules of the
plugins' (plugin_likes.py) and along the same way: the website counts, the plugins repository copies the numbers into
board-stats.json every hour, and the app reads them there.

They are shared under a random key and a yes of their own, in board_likes.json: who agreed that their plugins are counted
said nothing about their boards. Only a board of the list counts, and stars are for a board one of the screens here has.
tests/test_board_numbers.py."""
import asyncio
import logging
import re
import time
from pathlib import Path

import feedback
import plugin_likes
from i18n import t

LOG = logging.getLogger('screen_manager')
STATS_URL = 'https://raw.githubusercontent.com/MaxGramser/tessera-plugins/main/board-stats.json'
STATS_MAX = 256 * 1024
TTL = 10 * 60
# This app's own like or rating shows at once; board-stats.json has caught up with it by then.
FRESH = 2 * 3600
NAMES = ('likes', 'rating', 'ratings', 'homes')


class BoardLikes(plugin_likes.Likes):
    THINGS = 'boards'
    ID = re.compile(r'[a-z][a-z0-9-]{1,23}\Z')

    @staticmethod
    def _url(what, ident=''):
        return '/'.join(part for part in (feedback.API, 'community-boards', ident, what) if part)


def number(value, kinds=(int,)):
    return value if isinstance(value, kinds) and not isinstance(value, bool) and value >= 0 else None


class BoardNumbers:
    """`boards`: own_boards.OwnBoards with its community list. `read(url, kept, limit)`: a file of the plugins repository."""

    def __init__(self, data, boards, read):
        self.liker = BoardLikes(Path(data) / 'board_likes.json')
        self.boards, self.read = boards, read
        self.found, self.fresh, self.kept, self.checked = {}, {}, {'etag': None}, None

    async def refresh(self):
        if self.checked is not None and time.monotonic() - self.checked < TTL:
            return
        self.checked = time.monotonic()
        data = await self.read(STATS_URL, self.kept, STATS_MAX)
        found = data.get('boards') if isinstance(data, dict) and data.get('format') == 1 else None
        if isinstance(found, dict):
            self.found = {ident: {name: number(value.get(name), (int, float) if name == 'rating' else (int,)) for name in NAMES}
                          for ident, value in found.items() if isinstance(value, dict)}

    def here(self):
        """{id: version} of the listed boards the screens of this app have."""
        listed = ((record, self.boards.community.listed_as(record), key) for key, record in self.boards.records.items())
        return {entry['id']: str(record['shape']['own']['version']) for record, entry, key in listed
                if entry and self.boards.users(key)}

    def of(self, ident, here):
        """What the editor shows of one board: the public numbers, and this app's own like and stars."""
        told, at = self.fresh.get(ident, ({}, 0))
        numbers = {**self.found.get(ident, {}), **(told if time.monotonic() - at < FRESH else {})}
        return {'likes': numbers.get('likes') or 0, 'rating': numbers.get('rating'), 'ratings': numbers.get('ratings') or 0,
                'homes': numbers.get('homes') or 0, 'liked': self.liker.liked(ident), 'stars': self.liker.stars(ident), 'here': ident in here}

    def view(self, boards):
        """The list of community_boards.CommunityBoards.view with the numbers, and what this app shares."""
        here, sharing = self.here(), self.liker.view()
        return {'boards': [{**board, **self.of(board['id'], here)} for board in boards],
                'sharing': {name: sharing[name] for name in ('consented', 'counting', 'usable')}}

    def _tell(self, ident, **numbers):
        told, at = self.fresh.get(ident, ({}, 0))
        self.fresh[ident] = ({**(told if time.monotonic() - at < FRESH else {}), **numbers}, time.monotonic())
        return self.of(ident, self.here())

    async def _ask(self, going, **texts):
        try:
            return await going
        except ValueError as error:
            raise ValueError(t(f'addon.errors.{texts.get(str(error), texts["failed"])}')) from None

    async def like(self, ident, like, consent=False):
        """A heart for any board of the list, or that heart taken back, also from one that has left it."""
        if like:
            self.boards.community.entry(ident)
        result = await self._ask(self.liker.send(ident, like, consent), like_consent='plugins.like_consent', like_off='plugins.like_off',
                                 failed='plugins.like_failed')
        return self._tell(ident, **({'likes': result['likes']} if result['likes'] is not None else {}))

    async def rate(self, ident, stars):
        """One to five stars for a listed board a screen here has, or None to take them back."""
        here = self.here()
        if stars is not None and ident not in here:
            raise ValueError(t('addon.errors.boards.rate_not_here'))
        result = await self._ask(self.liker.rate(ident, stars, here.get(ident)), rate_off='plugins.like_off', failed='plugins.rate_failed')
        return self._tell(ident, **({'rating': result['rating'], 'ratings': result['ratings']} if result['ratings'] is not None else {}))

    async def count(self, on):
        """Counting on (sent at once) or off (the website forgets this app's boards first)."""
        await self._ask(self.liker.set_counting(on), rate_off='plugins.like_off', failed='plugins.count_failed')
        await self.tick()

    async def tick(self):
        """Counting's turn: the listed boards of the screens here, once a day and after a change; nothing while it is off."""
        boards = [{'id': ident, 'version': version} for ident, version in sorted(self.here().items())]
        if self.liker.usage_due(boards) and await self.liker.send_usage(boards):
            LOG.info('Boards counted at Tessera: %d', len(boards))

    async def counting(self):
        while True:
            await asyncio.sleep(60)
            try:
                await self.tick()
            except Exception as error:   # the next minute tries again
                LOG.info('Board counting skipped (%s)', error)
