"""The items of a to-do list, on its tile and in its card (docs/TODO.md)."""
import logging
import time
from datetime import datetime, timezone

import todo_feed

LOG = logging.getLogger('screen_manager')


class Todos:
    def boot_todos(self):
        # The to-do lists' items from Home Assistant (docs/TODO.md), and when each list last went to a screen.
        self.todos = todo_feed.TodoService(self.ha)
        self.todo_sent = {}

    async def todo_loop(self):
        """Do what a screen asks of a to-do list (todo_feed.request): tick an item, add one, rename or remove one."""
        while True:
            request = await self.ha.todo_requests.get()
            try:
                await self.answer_todo(request)
            except Exception as error:   # one screen's request never ends the app
                LOG.info('A to-do list was not changed (%s)', type(error).__name__)

    async def answer_todo(self, request):
        """One screen's request: a to-do tile of its own layout (by its place `i` and its entity), the item by the
        number the app gave it (`n`), and the text it typed (`t`). The list's own change comes back from Home Assistant
        through the subscription, to every screen that shows the list."""
        if not isinstance(request, dict):
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        layout, screen = self.layout_of(inbox), self.screen(inbox) if isinstance(inbox, str) else None
        if not layout or not screen:
            return
        try:
            index = int(request.get('i'))
            number = int(request.get('n') or 0)
        except (TypeError, ValueError):
            return
        tiles = layout['tiles']
        if not 0 <= index < len(tiles) or tiles[index]['entity'] != request.get('entity') or not tiles[index]['entity'].startswith('todo.'):
            return
        tile, action = tiles[index], request.get('a')
        entity = tile['entity']
        if action not in todo_feed.ACTIONS:
            return
        features = ((self.ha.states.get(entity) or {}).get('attributes') or {}).get('supported_features') or 0
        may = todo_feed.flags(tile, features)
        allowed = {'tick': todo_feed.MAY_TICK, 'untick': todo_feed.MAY_TICK, 'add': todo_feed.MAY_ADD,
                   'rename': todo_feed.MAY_RENAME, 'remove': todo_feed.MAY_REMOVE, 'clear': todo_feed.MAY_CLEAR}[action]
        if not may & allowed:
            return
        uid = self.todos.numbers.uid(entity, number) if number else None
        call = todo_feed.request(action, self.todos.of(entity), uid, request.get('t'), features)
        if not call:
            return
        service, data = call
        await self.ha.request('call_service', domain='todo', service=service, service_data=data,
                              target={'entity_id': entity})

    async def sync_todos(self):
        """Home Assistant sends the items of every to-do list a screen shows, and of the editor's last preview."""
        if not hasattr(self.ha, 'subscribe_todo'):
            return
        wanted = todo_feed.wanted_lists([layout.get('tiles', []) for layout in self.layouts.values()] + [self.preview_tiles])
        try:
            await self.todos.sync(wanted)
        except Exception as error:
            LOG.warning('To-do lists were not brought up to date (%s)', type(error).__name__)

    def todo_extras(self, tile, features=None, caps=None):
        """A to-do tile's `x.todo` (todo_feed.card): the list's items in the tile's order, for a screen that draws
        them (its hello says todo_card); a screen without the card gets no layout with a to-do tile (needs_firmware)."""
        if features is not None and todo_feed.FEATURE not in features:
            return None
        entity = tile['entity']
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        supported = ((self.ha.states.get(entity) or {}).get('attributes') or {}).get('supported_features') or 0
        self.todo_sent[entity] = time.monotonic()
        return todo_feed.card(tile, self.todos.of(entity), self.todos.numbers.of(entity), supported, tz,
                              datetime.now(tz), todo_feed.keeps(caps))

    def todo_due(self, tile):
        """A list with a due date is sent again each minute: an item turns late, and tomorrow turns into today."""
        entity = tile['entity']
        if not any(item.get('due') for item in self.todos.of(entity) or []):
            return False
        return time.monotonic() - self.todo_sent.get(entity, 0) > 60
