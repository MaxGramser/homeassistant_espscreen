"""The websocket with Home Assistant: made, kept, closed when nothing answers and made again, and what comes in over it:
every state, the registries' changes, the events and the lists a tile follows."""
import asyncio
import contextlib
import logging
import time

from aiohttp import WSMsgType

import alarm_screens
import ha_entities
import preview_events
import template_service
from home_assistant.answers import Refused
from home_assistant.events import STATE_EVENT

LOG = logging.getLogger('screen_manager')

# Home Assistant's first list of every state (ha_entities.py): a large home on a small machine needs well over the 15 s
# of a command (GitHub #428). Whether Home Assistant still listens is asked with its own `ping` every PING_SECONDS; a
# pong that does not come within PONG_SECONDS closes the link and run() makes it again (#399). A slow action (a
# call_service is answered when the action is done) says nothing about that and never closes the link.
ENTITIES_SECONDS = 180
PING_SECONDS = 30
PONG_SECONDS = 20
# How long after the first of several changes of one kind the app reads them, all at once.
SETTLE_SECONDS = 1
RETRY_SECONDS = 5


class Link:
    registry_interval = 600   # a full read of the registries when nothing said they changed

    def boot_link(self):
        self.ws = None
        self.next_id = 0
        self.pending = {}
        self.online = False
        # `connection` grows with every websocket: a subscription lives as long as the websocket it was made on. A
        # template's and a to-do list's (template_service.py, todo_feed.py): its id, and who takes its events.
        self.connection = 0
        self.template_subs = {}
        # The states follow Home Assistant's `subscribe_entities` (ha_entities.py, GitHub #315): the id of that
        # subscription on this connection and the first list's arrival.
        self.entities_sub, self.entities_ready = None, None
        self.states = {}
        # Entity ids whose state changed since the manager last looked; it only rebuilds those tiles.
        self.dirty = set()
        # Entity ids the manager cares about; None wakes it for every state change.
        self.relevant = None
        self.changed = asyncio.Event()
        self.state_events = preview_events.Changes()   # for unsaved previews, which follow entities no screen shows
        self.on_alarm = lambda entity: None  # an alarm panel's state changed: the manager sends it at once (alarm_now)

    async def request(self, kind, wait=15, **data):
        """One websocket command and its result. `wait`: seconds before it counts as lost; an LLM's answer (layoutbot)
        takes longer than any other command."""
        if self.ws is None or self.ws.closed:
            raise ConnectionError("Home Assistant isn't connected.")
        self.next_id += 1
        key = self.next_id
        future = asyncio.get_running_loop().create_future()
        self.pending[key] = future
        try:
            await self.ws.send_json({'id': key, 'type': kind, **data})
            return await asyncio.wait_for(future, wait)
        finally:
            self.pending.pop(key, None)

    async def listen_for_answers(self):
        """While connected: Home Assistant's `ping` every PING_SECONDS. A link that stays open but where Home Assistant
        no longer answers (GitHub #399: a busy network for hours) is closed when the pong does not come, and run()
        connects again. Ends when the pong is missed or the task is cancelled with the link."""
        while True:
            await asyncio.sleep(PING_SECONDS)
            try:
                await self.request('ping', wait=PONG_SECONDS)
            except TimeoutError:
                LOG.warning('Home Assistant answered no ping in %d s: connecting again', PONG_SECONDS)
                if self.ws is not None and not self.ws.closed:
                    await self.ws.close()
                return

    async def read(self):
        async for msg in self.ws:
            if msg.type != WSMsgType.TEXT:
                continue
            data = msg.json()
            if data.get('type') in ('pong', 'result'):
                self.take_answer(data)
            elif data.get('type') == 'event':
                self.take_push(data.get('id'), data.get('event', {}))
        raise ConnectionError('Home Assistant connection lost.')

    def take_answer(self, data):
        future = self.pending.get(data.get('id'))
        if not future or future.done():
            return
        if data['type'] == 'pong' or data.get('success'):
            future.set_result(data.get('result'))
            return
        error = data.get('error') if isinstance(data.get('error'), dict) else {}
        future.set_exception(Refused(str(error.get('message') or ''), str(error.get('code') or '')))

    def take_push(self, subscription, event):
        """What Home Assistant sends unasked: the states, a list or a template a tile follows, or an event."""
        callback = self.template_subs.get(subscription)
        if self.entities_sub is not None and subscription == self.entities_sub:
            self.take_entities(event)
        elif callback is not None:
            callback(event)
        else:
            self.take_event(event)

    async def follow_entities(self, reader=None):
        """Every state of Home Assistant, kept up to date by `subscribe_entities` as its frontend does (ha_entities.py):
        returns once the first list is in `self.states`. A Home Assistant without that command gets the old way, every
        state in one message and each change whole."""
        self.entities_ready = asyncio.get_running_loop().create_future()
        # Registered before the request: the first list may come right behind the answer.
        self.entities_sub = self.next_id + 1
        try:
            await self.request('subscribe_entities')
        except Refused:
            self.entities_sub = None
            await self.request('subscribe_events', event_type=STATE_EVENT)
            self.states = {s['entity_id']: s for s in await self.request('get_states', wait=ENTITIES_SECONDS)}
            return
        # A large home on a small machine takes a while to put its first list together (GitHub #428: 6,360 entities);
        # a link that is lost meanwhile ends the wait at once.
        waiting = [self.entities_ready] + ([reader] if reader is not None else [])
        done, _ = await asyncio.wait(waiting, timeout=ENTITIES_SECONDS, return_when=asyncio.FIRST_COMPLETED)
        if reader is not None and reader in done:
            await reader
        if not self.entities_ready.done():
            raise TimeoutError('no list of states from Home Assistant')

    def take_entities(self, update):
        """One message of the entities subscription. The first of a connection is the whole list and replaces what the
        app kept (run() then tells everyone at once); a later one says each entity it touched, as a state_changed did."""
        if not self.entities_ready.done():
            states = {}
            ha_entities.apply(states, update)
            self.states = states
            self.entities_ready.set_result(True)
            return
        for eid in ha_entities.apply(self.states, update):
            self.touched(eid)

    def touched(self, eid):
        """An entity changed, whichever way Home Assistant said so: the sync loop's next round takes it along when a
        screen shows it, and an alarm goes out at once beside it. An unsaved preview may show any other."""
        self.state_events.notify(eid)
        if self.relevant is None or eid in self.relevant:
            self.dirty.add(eid)
            self.changed.set()
            if alarm_screens.is_alarm(eid):
                self.on_alarm(eid)

    async def subscribe_template(self, template, callback):
        """A render_template subscription (a template tile, template_service.py): `callback(event)` takes each result
        Home Assistant sends ({"result": ...} or {"error": ..., "level": ...}); returns its id for unsubscribe_template."""
        if self.ws is None or self.ws.closed:
            raise ConnectionError("Home Assistant isn't connected.")
        # Registered before the request: the first result may come right behind the answer.
        key = self.next_id + 1
        self.template_subs[key] = callback
        try:
            await self.request('render_template', template=template, report_errors=True, strict=False, timeout=3)
        except Refused as error:
            self.template_subs.pop(key, None)
            raise template_service.Refused(error.detail) from None
        except BaseException:
            self.template_subs.pop(key, None)
            raise
        return key

    async def unsubscribe_template(self, key):
        if self.template_subs.pop(key, None) is not None:
            await self.request('unsubscribe_events', subscription=key)

    async def subscribe_todo(self, entity, callback):
        """A to-do list's items (todo_feed.TodoService): `callback(event)` takes the whole list ({"items": [...]}) each
        time Home Assistant sends it, which is once at the start and after every change; returns its id for
        unsubscribe_todo. A list Home Assistant does not have is Refused."""
        if self.ws is None or self.ws.closed:
            raise ConnectionError("Home Assistant isn't connected.")
        # Registered before the request: the first list comes right behind the answer. The id is a subscription's, as
        # a template's is, so the two share the table read() looks in.
        key = self.next_id + 1
        self.template_subs[key] = callback
        try:
            await self.request('todo/item/subscribe', entity_id=entity)
        except BaseException:
            self.template_subs.pop(key, None)
            raise
        return key

    async def unsubscribe_todo(self, key):
        if self.template_subs.pop(key, None) is not None:
            await self.request('unsubscribe_events', subscription=key)

    def describe_close(self, connected):
        """Why and after how long the websocket ended; helps explain unexpected reconnects in the log."""
        if connected is None:
            return ''
        ws = self.ws
        reason = ws.exception() if ws is not None else None
        return ' after %d s, close code %s%s' % (time.monotonic() - connected, ws.close_code if ws is not None else None,
                                            f', {type(reason).__name__}' if reason else '')

    def ws_url(self):
        return ('ws://supervisor/core/websocket' if self.base == 'http://supervisor/core/api'
                else self.base.replace('http://', 'ws://').replace('https://', 'wss://') + '/websocket')

    async def sign_in(self, ws):
        await ws.receive_json(timeout=15)
        await ws.send_json({'type': 'auth', 'access_token': self.token})
        if (await ws.receive_json(timeout=15)).get('type') != 'auth_ok':
            raise ConnectionError('Home Assistant authentication failed.')

    @contextlib.asynccontextmanager
    async def websocket(self):
        """A websocket of its own, authenticated, for a conversation that has many answers (a live camera's WebRTC,
        camera_source.py): it ends with the conversation, and Home Assistant ends the session with it."""
        async with self.session.ws_connect(self.ws_url(), heartbeat=30, max_msg_size=4*1024*1024) as ws:
            await self.sign_in(ws)
            yield ws

    async def run(self):
        """The link for as long as the app runs: made again a few seconds after it ends, for whatever reason."""
        while True:
            self.reader, self.prober, self.connected = None, None, None
            try:
                async with self.session.ws_connect(self.ws_url(), heartbeat=30, max_msg_size=0) as ws:
                    await self.connect(ws)
                    await self.keep_up()
            except (ConnectionError, TimeoutError, OSError, ValueError) as error:
                LOG.warning('Home Assistant temporarily unavailable (%s)%s', type(error).__name__, self.describe_close(self.connected))
            except Exception as error:
                LOG.warning('Restarting connection (%s)%s', type(error).__name__, self.describe_close(self.connected))
            finally:
                await self.disconnect()
            await asyncio.sleep(RETRY_SECONDS)

    async def connect(self, ws):
        """A new websocket until the app knows all it needs: signed in, subscribed, every state and registry read."""
        self.ws = ws
        self.connection += 1
        self.template_subs = {}
        self.entities_sub = None
        await self.sign_in(ws)
        self.reader = asyncio.create_task(self.read())
        for event_type in self.takers:
            if event_type != STATE_EVENT:
                await self.request('subscribe_events', event_type=event_type)
        await self.follow_entities(self.reader)
        await self.registries()
        # The config first: its language decides the language of the words for states (app 0.2.90).
        await self.read_config()
        await self.refresh_services()
        self.online = True
        self.changed.set()
        self.state_events.notify()
        self.connected = time.monotonic()
        LOG.info('Home Assistant connected')
        self.prober = asyncio.create_task(self.listen_for_answers())

    async def keep_up(self):
        """The registries and the actions read again when Home Assistant reports a change (debounced), the registries
        with a slow fallback; a full fetch is about 1 MB of JSON and used to run every 30 s. Ends with the reader."""
        fetched = time.monotonic()
        while True:
            waiters = [asyncio.ensure_future(event.wait()) for event in (self.registry_changed, self.services_changed)]
            try:
                done, _ = await asyncio.wait([self.reader, *waiters], timeout=30, return_when=asyncio.FIRST_COMPLETED)
            finally:
                for waiter in waiters:
                    waiter.cancel()
            if self.reader in done:
                await self.reader
            if self.services_changed.is_set():
                # A screen that reconnects registers its actions one after the other.
                await asyncio.sleep(SETTLE_SECONDS)
                self.services_changed.clear()
                await self.reread_services()
            if self.registry_changed.is_set():
                await asyncio.sleep(SETTLE_SECONDS)
                self.registry_changed.clear()
            elif time.monotonic() - fetched < self.registry_interval:
                continue
            await self.registries()
            fetched = time.monotonic()
            self.changed.set()

    async def reread_services(self):
        if self.config_stale:
            await self.read_config()
        await self.refresh_services()
        if self.esphome_services:
            self.esphome_services = False
            self.changed.set()

    async def disconnect(self):
        if self.online:
            LOG.info('Home Assistant connection closed%s', self.describe_close(self.connected))
        self.online = False
        self.ws = None
        if self.prober:
            self.prober.cancel()
        if self.reader:
            self.reader.cancel()
            with contextlib.suppress(asyncio.CancelledError, Exception):
                await self.reader
        for future in self.pending.values():
            if not future.done():
                future.set_exception(ConnectionError('Connection lost.'))
