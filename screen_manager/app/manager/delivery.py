"""What reaches a screen, and when: one pass over every screen after each change, its layout once and then its values,
pings in between and everything again where a screen lost it (docs/TILE_MEMORY.md, docs/PAGES.md)."""
import asyncio
import logging
import time
from datetime import datetime, timezone

import core
import drawn_text
import energy_history
import i18n
import page_delivery
import page_service
import preview_questions
import storage
import tile_icons
import value_pace
from core import encode, header_items, message_action, revision, SETTINGS_BESIDE_BLOCK
from home_assistant.answers import ANSWER_TIMEOUT_SECONDS, Refused
from i18n import english
from page_capabilities import CapabilityCache, identity as page_identity
from page_layout import FORMAT as PAGE_FORMAT, LayoutError

LOG = logging.getLogger('screen_manager')

# Keepalive cadence. Firmware 0.2.33+ gets a small ping carrying the layout revision; every
# layout message declares this number, so the firmware sizes its feed watchdog from it
# (firmware 0.2.22+). Firmware before 0.2.33 still gets the whole layout every round.
KEEPALIVE_SECONDS = 120

# Safety net for screens that answer every ping: everything again once an hour.
FULL_REPEAT_SECONDS = 3600

# Inbox states after which a screen needs the whole layout again: a restart, a ping that
# did not match, or a tile state that never arrived. Guarded so a slow batch cannot loop.
# Firmware built before the English translation still reports the Dutch originals, so both
# forms are recognised until every board has been reflashed.
RESEND_STATES = frozenset({
    'Ready for tile configuration', 'Resend needed', 'Loading tiles',
    'Klaar voor tegelconfiguratie', 'Indeling opnieuw nodig', 'Tegels laden',
})
RESEND_GUARD_SECONDS = 120
# The longest pause between two rounds with a screen that keeps failing them (Delivery.breathe). Without one a screen that
# is on but never answers got a full round every few seconds, each an action call that Home Assistant writes down
# (GitHub PR 535; TR-C7WZK8 had 871 in one log).
RETRY_MOST_SECONDS = 30
ANSWER_RETRY_SECONDS = 30


class Delivery:
    def boot_delivery(self):
        # sent: per inbox what the screen holds ({'layout', 'header', 'states', 'rev'}); status: how the
        # delivery went, in English with its key (the editor shows it in its own language, app 0.2.90);
        # last: the last full send; pinged: the last keepalive ping.
        self.sent, self.status, self.last, self.pinged = {}, {}, {}, {}
        self.page_senders = {}
        self.page_capabilities = CapabilityCache(self.path.parent / 'page-capabilities.json')
        # Resolved values, not a second editable document. Dependencies let one
        # HA change refresh every affected page and leave unrelated bars alone.
        self.page_values = {}
        self._seen_registry = None
        # A tile drawn from sensors goes to its screen at most once every few seconds (value_pace.py, GitHub #539), and
        # the timer that wakes the sync loop at the next beat.
        self.value_pace, self._pace_wake = value_pace.ValuePace(), None
        # Answers (firmware 0.2.49+): when to send everything again after one said the screen lacks something,
        # how often that failed in a row, and actions Home Assistant refused to answer for.
        self.retry_at, self.retries, self.no_answers = {}, {}, set()
        # Each screen's running pass of the sync loop, and what changed meanwhile for its next (start_pass); None: all of it.
        self.passes, self.owed = {}, {}
        self.failed_rounds = {}  # inbox: rounds in a row that failed (breathe)

    def page_sender(self, inbox, screen):
        if inbox not in self.page_senders:
            async def send(message):
                current = self.screen(inbox) or screen
                return await self.ha.send(inbox, message, message_action(current.get('node')), respond=True)
            self.page_senders[inbox] = page_delivery.Sender(send, screen.get('name') or inbox)
            self.page_senders[inbox].on_storage = lambda record: self.storage.heard(inbox, storage.card_of(record))
            self.page_capabilities.restore(inbox, screen, self.page_senders[inbox])
        sender = self.page_senders[inbox]
        marker = page_identity(screen)
        previous = getattr(sender, 'device_marker', None)
        if previous is not None and any(previous.get(key) != value for key, value in marker.items()):
            sender.disconnected()
            sender.last_protocol = None
            sender.last_tile_sizes = {'single', 'wide', 'full'}
            self.page_capabilities.restore(inbox, screen, sender)
        sender.device_marker = {**(previous or {}), **marker}
        return sender

    async def probe_pages(self, inbox, screen):
        """Learn capabilities before the first Save, once per device connection.

        A hello grants a delivery session, so do not send another while that
        session is in use. Firmware/node changes invalidate cached capability.
        """
        sender = self.page_sender(inbox, screen)
        if sender.protocol is None and self.answers(inbox, screen):
            # Only a screen without tiles is probed: its hello says so, and the screen asks for its first tiles.
            await sender.probe(empty=inbox not in self.layouts)
            self.page_capabilities.remember(inbox, screen, sender)
        return sender

    async def send_auxiliary(self, inbox, message, action, request):
        preview = preview_questions.asking(inbox)
        if preview:
            try: view = int(request.get('view') or 0)
            except (ValueError, TypeError): return False
            preview.said.append({**message, 'view': view})
            return True
        sender = self.page_senders.get(inbox)
        if sender and sender.protocol == 2:
            try: view = int(request.get('view', 0))
            except (ValueError, TypeError): return False
            return await sender.auxiliary({**message, 'view': view}, session=request.get('session'), revision=request.get('rev'))
        if request.get('session') or request.get('rev'):
            # A delayed v2 request must never fall through to an unscoped legacy
            # reply after disconnect, restart or a device replacement.
            return False
        await self.ha.send(inbox, message, action)
        return True

    def page_scope(self, inbox):
        """Bind unsolicited images to the configuration that requested them."""
        sender = self.page_senders.get(inbox)
        return {'session': sender.session, 'rev': sender.confirmed} if sender else {}

    def page_region(self, inbox=None):
        """What a layout's begin says besides its pages: the region, and for a screen that may be turned the way it is to
        hang (firmware 0.53.0+, "upright"), so a turn is another configuration and goes out even with the same grid."""
        region = {'keepalive': KEEPALIVE_SECONDS, 'clock_24h': self.region.clock_24h(),
                  'numbers': self.region.number_style(), 'group_min': self.region.group_min(),
                  'percent_space': self.region.percent_space()}
        if inbox and self.turnable(inbox):
            region['upright'] = self.wanted_way(inbox) == 'portrait'
        return region

    # ----- Answers from the screen (firmware 0.2.49+) -----
    def answers(self, inbox, screen):
        """True when the screen's message action can answer, so a ping learns at once what the screen holds."""
        action = self.transport(inbox, screen)
        return bool(action) and action in getattr(self.ha, 'responses', ()) and action not in self.no_answers

    def answered(self, inbox, screen, answer):
        """Act on a screen's answer to a ping: everything again when it lacks the layout or a tile, or refused one."""
        status = answer.get('status') if isinstance(answer, dict) else None
        if not isinstance(status, str):
            return
        if status not in RESEND_STATES and not status.startswith('Error'):
            self.retries.pop(inbox, None)
            return
        failures = self.retries.get(inbox, 0)
        due = self.last.get(inbox, 0) + min(RESEND_GUARD_SECONDS, ANSWER_RETRY_SECONDS * 2 ** failures)
        name = (screen or {}).get('name') or inbox
        if time.monotonic() >= due:
            LOG.info('%s answered "%s"; sending everything again', name, status)
            self.retries[inbox] = failures + 1
            self.retry_at.pop(inbox, None)
            self.sent.pop(inbox, None)
            self.ha.changed.set()
        elif inbox not in self.retry_at:
            LOG.info('%s answered "%s"; sending everything again in %d s', name, status, max(1, round(due - time.monotonic())))
            self.retries[inbox] = failures + 1
            self.retry_at[inbox] = due

    def layout_message(self, inbox, layout, screen):
        tiles = layout['tiles']
        # Grid positions (firmware 0.2.26+; older firmware ignores them and packs the entities in order). A layout
        # made on another grid than the one the screen reports (the screen was flashed as another board and kept
        # its name) goes out packed in order, so every tile still lands in a cell that exists.
        slots = [t['slot'] for t in tiles]
        if isinstance(screen.get('shape'), dict) and not self.grid_of(screen).holds(tiles):
            slots = self.grid_of(screen).pack(tiles)
        message = {'v': 1, 'op': 'layout', 'inbox': inbox, 'title': layout['title'], 'entities': [t['entity'] for t in tiles],
                   'slots': slots, 'keepalive': KEEPALIVE_SECONDS}
        if 'pages' in layout:
            message['pages'] = layout['pages']
        # A title of its own for a page (firmware 0.2.90+, app 0.2.105): one entry per page, an empty one meaning
        # the screen's own title. Left out when no page has one, so nothing travels for the screens that never
        # set one; older firmware ignores the key and every page keeps the screen's title as before.
        if layout.get('page_titles'):
            message['page_titles'] = layout['page_titles']
        # A screen that owns its settings (firmware 0.2.49+) gets none: they would overwrite what changed on it.
        if 'settings' in layout and self.setting_entities(screen) is None:
            # `settings` is the fixed eleven-key block older firmware insists on; everything added
            # later travels as its own key, which firmware that predates it simply ignores.
            message['settings'] = {k:v for k,v in layout['settings'].items() if k not in SETTINGS_BESIDE_BLOCK}
            message['swipe_pages'] = layout['settings'].get('swipe_pages',False)
            message['auto_home'] = layout['settings'].get('auto_home',True)
            message['auto_home_seconds'] = layout['settings'].get('auto_home_seconds',120)
            if self.turns(screen):
                message['rotation'] = layout['settings'].get('rotation',0)
        # The clock and the number format of Settings -> Language & region (app 0.2.90), the same on every screen; firmware
        # before 0.2.76 ignores both and keeps a clock setting of its own.
        message['clock_24h'] = self.region.clock_24h()
        message['numbers'] = self.region.number_style()
        # From 1234 or 12.345 on, and the space before "%" of the language (firmware 0.2.76+, app 0.2.90).
        message['group_min'] = self.region.group_min()
        message['percent_space'] = self.region.percent_space()
        if 'settings' in message:
            message['settings']['clock_24h'] = message['clock_24h']
        # The revision the screen echoes on every ping (firmware 0.2.33+; older firmware ignores it).
        message['rev'] = revision(message)
        return message

    async def sync_pages(self, inbox, record, screen, dirty=None, force=False, context=None):
        return await page_service.sync_pages(self, inbox=inbox, record=record, screen=screen, dirty=dirty, force=force, context=context)

    async def sync_one(self, inbox, layout, force=False, screen=None, dirty=None):
        with self.drawing(inbox, screen):
            return await self._sync_screen(inbox, layout, force, screen, dirty)

    def drawing(self, inbox, screen=None):
        """`with self.drawing(inbox):` what is written inside is for this screen: the icons of its own it carries beside
        the fixed set (every icon there is for a screen that says so, core.draws_all_icons), and whether its firmware draws an icon that stands in a text (core.draws_text_icons: its hello or
        its Screen features), so an emoji in a name or a title is that icon there and is left out elsewhere."""
        said = getattr(self.page_senders.get(inbox), 'features', None) or ()
        screen = screen or self.screen(inbox) or {}
        icons = tile_icons.every() if core.draws_all_icons(screen, said) else self.icons.on_screen(inbox)
        return drawn_text.drawing(icons, core.draws_text_icons(screen, said))

    async def _sync_screen(self, inbox, layout, force=False, screen=None, dirty=None):
        """Send the screen what it lacks; True when something went out.

        `dirty` is the set of entity ids whose state changed since the last pass: only their tiles
        (and the top bar, when it shows one of them) are rebuilt, the other messages are reused as
        sent. None rebuilds every message and sends the differences; `force` sends everything."""
        if screen is None:
            screen = self.screen(inbox) or {}
        # The words go in the language this screen's firmware speaks, which is the old one until its update (app 0.2.90).
        context = i18n.screen_context(screen)
        token = i18n.SCREEN.set(context)
        try:
            record = self.store.get(inbox)
            if record and record['format'] == PAGE_FORMAT:
                sender = await self.probe_pages(inbox, screen)
                if sender.protocol == 2:
                    return await self.sync_pages(inbox, record, screen, dirty, force, context)
                try:
                    layout = self.layouts.legacy(inbox)
                except LayoutError:
                    self.status[inbox] = 'Update screen to use the new titlebar and layout'
                    return False
            return await self._sync_one(inbox, layout, force, screen, dirty, context)
        finally:
            i18n.SCREEN.reset(token)

    async def _sync_one(self, inbox, layout, force, screen, dirty, context):
        needed = self.needs_firmware(inbox, layout, screen)
        if needed:
            self.status[inbox]=english('addon.status.firmware_needed', version=needed)
            return False
        if self.missing_module(inbox, layout, screen):
            self.status[inbox] = english('addon.status.not_built')
            return False
        tiles = layout['tiles']
        layout_msg = self.layout_message(inbox, layout, screen)
        try:
            encode(layout_msg)
        except ValueError:
            # Saved by an app before 0.2.78, which didn't check this: nothing to retry until the layout changes.
            self.status[inbox] = english('addon.status.too_large')
            return False
        previous = self.sent.get(inbox)
        # A screen that now speaks another language (an update, or its sensor reporting after a restart) gets every
        # message written anew.
        full = force or not previous or previous['layout'] != layout_msg or dirty is None or previous.get('context') != context
        # The top bar right after the layout (firmware 0.2.32+; older firmware draws the clock of show_clock).
        header_msg = None
        if self.supports_header(inbox, screen):
            bar = {item['entity'] for item in header_items(layout) if item['type'] == 'entity'}
            if full or previous['header'] is None or bar & dirty:
                # This route has no hello, so none of the screen's own items (firmware 0.38.0) either.
                header_msg = self.header_message(layout, frozenset())
            else:
                header_msg = previous['header']
        states = []
        for i, tile in enumerate(tiles):
            reuse = not full and i < len(previous['states']) and tile['entity'] not in dirty and dirty.isdisjoint(self.related_entities(tile, inbox))
            if reuse and tile['entity'].startswith('weather.') and self.forecast_due(tile['entity']):
                reuse = False
            if reuse and tile['entity'].startswith('calendar.') and self.calendar_due(tile):
                reuse = False
            if reuse and tile['entity'].startswith('todo.') and self.todo_due(tile):
                reuse = False
            if reuse and tile['entity'] in energy_history.TILES and self.energy_due(tile):
                reuse = False
            # Drawn anew only because sensors changed: it waits for its beat (value_pace.py).
            if not reuse and not full and i < len(previous['states']) and self.paced((inbox, i), {tile['entity'], *self.related_entities(tile, inbox)}, dirty):
                reuse = True
            # A screen on this route has no hello, and none of the flags a newer option needs.
            states.append(previous['states'][i] if reuse else await self.tile_message(i, tile, features=frozenset(), inbox=inbox))
        outgoing = []
        if force or not previous or layout_msg != previous['layout']:
            outgoing.append(layout_msg)
        if header_msg is not None and (force or not previous or header_msg != previous['header']):
            outgoing.append(header_msg)
        for i, message in enumerate(states):
            if force or not previous or i >= len(previous['states']) or message != previous['states'][i]:
                outgoing.append(message)
        action = self.transport(inbox, screen)
        for message in outgoing:
            # Save during transmission aborts the old batch, then starts a full new layout.
            if self.layouts.get(inbox) != layout:
                self.sent.pop(inbox, None)
                return True
            await self.ha.send(inbox, message, action)
        # `rev` is the revision of the layout message the screen holds: a layout brought in step without being
        # sent (settings the screen reported itself, see store_settings) keeps the one it had.
        sent_layout = any(message is layout_msg for message in outgoing)
        rev = layout_msg['rev'] if sent_layout or not previous else previous.get('rev', layout_msg['rev'])
        self.sent[inbox] = {'layout': layout_msg, 'header': header_msg, 'states': states, 'rev': rev, 'context': context}
        # The hourly timer follows a real full transmission; any message refreshes the screen's
        # feed window, so the ping timer follows whatever went out (a rebuild without differences,
        # after a registry refresh, must not postpone the ping).
        if force or not previous:
            self.last[inbox] = time.monotonic()
        if outgoing:
            self.pinged[inbox] = time.monotonic()
        self.status[inbox] = english('addon.status.sent')
        # A screen that answers confirms a new layout at once: a ping after the batch says whether it holds
        # the layout and every tile, or which part is missing (firmware 0.2.49+).
        if sent_layout and self.answers(inbox, screen):
            await self.ping(inbox, screen)
        return bool(outgoing)

    async def ping(self, inbox, screen):
        """Keepalive for firmware 0.2.33+: the layout revision only; the screen asks for the rest itself. A screen
        that can answer (firmware 0.2.49+) is asked to, so a missing layout or tile is sent again right away."""
        sent = self.sent.get(inbox)
        if not sent:
            return
        if sent.get('protocol') == 2:
            await self.page_senders[inbox].ping()
            self.pinged[inbox] = time.monotonic()
            return
        message = {'v': 1, 'op': 'ping', 'rev': sent['rev'], 'keepalive': KEEPALIVE_SECONDS}
        action = self.transport(inbox, screen)
        if not self.answers(inbox, screen):
            await self.ha.send(inbox, message, action)
            self.pinged[inbox] = time.monotonic()
            return
        try:
            answer = await self.ha.send(inbox, message, action, respond=True)
        except TimeoutError:
            # Busy or gone: the text inbox and the next ping still tell.
            LOG.info('%s did not answer its ping within %d s', (screen or {}).get('name') or inbox, ANSWER_TIMEOUT_SECONDS)
            answer = None
        except Refused as error:
            if 'response' not in error.detail.lower():
                raise
            # Home Assistant listed an answer but will not give one: ask this screen no more, ping it as before.
            LOG.warning('Home Assistant gives no answer for %s (%s); pinging it without', action, error.detail)
            self.no_answers.add(action)
            await self.ha.send(inbox, message, action)
            answer = None
        self.pinged[inbox] = time.monotonic()
        self.answered(inbox, screen, answer)

    def take_dirty(self):
        """Entity ids that changed since the last pass, or None when everything must be rebuilt."""
        dirty = getattr(self.ha, 'dirty', None)
        if dirty is None:
            return None
        self.ha.dirty = set()
        registry = getattr(self.ha, 'registry', None)
        if registry is not self._seen_registry:
            # A new registry can change names and display precision: rebuild everything once.
            self._seen_registry = registry
            dirty = None
        # The tiles drawn from sensors whose beat came (value_pace.py): their sensors count as changed once more.
        again, due = self.value_pace.beat(time.monotonic())
        if dirty is not None:
            dirty |= again
        if self._pace_wake is not None:
            self._pace_wake.cancel()
            self._pace_wake = None
        if due is not None:
            # Wakes the sync loop at the next beat; a pass sooner simply keeps the tiles that wait.
            self._pace_wake = asyncio.get_running_loop().call_later(max(0.0, due - time.monotonic()), self.ha.changed.set)
        return dirty

    def paced(self, key, shown, dirty):
        """Whether a tile or a page's top bar, which shows the entities `shown` and is drawn anew because of `dirty`,
        keeps what it sent until its beat: only sensors changed and it went out within the beat (value_pace.py, GitHub
        #539). `key` names it on its screen."""
        return not self.value_pace.go(key, set(shown) & dirty, time.monotonic())

    async def run(self):
        try:
            await self.sync_rounds()
        finally:
            for task in list(self.passes.values()):
                task.cancel()

    async def sync_rounds(self):
        """The sync loop: what changed in Home Assistant goes to the screens, every screen in a pass of its own."""
        while True:
            try:
                await asyncio.wait_for(self.ha.changed.wait(), timeout=20)
            except TimeoutError:
                pass
            self.ha.changed.clear()
            await asyncio.sleep(0.25)
            if not self.ha.online:
                self.sent.clear()
                for sender in self.page_senders.values(): sender.disconnected()
                # States made over the REST API are gone once Home Assistant restarts: publish them again.
                self.published.clear()
                self.notify()
                continue
            for event in getattr(self.ha,'setting_events',[])[:]:
                try:
                    self.screen_setting_event(event)
                except (ValueError, TypeError, AttributeError) as error:
                    LOG.warning('A setting %s reported by %s was not kept (%s)', event.get('key') if isinstance(event, dict) else '?',
                                event.get('inbox') if isinstance(event, dict) else '?', error)
            if hasattr(self.ha,'setting_events'): self.ha.setting_events.clear()
            dirty = self.rest_turn(self.take_dirty())
            if self.region.pinned and self.resolve_clock_pin():
                self.language_changed()
            screens_key = self._screens_key
            screens = self.screens()
            self.refresh_page_records()
            changed = self._screens_key != screens_key
            self.ha.relevant = self.watched_entities()
            await self.sync_templates()
            await self.sync_todos()
            # A setting changed on a screen that owns them: the editor shows it.
            settings_key = self.settings_states_key()
            if settings_key != self._settings_key:
                self._settings_key, changed = settings_key, True
            # Each screen in a pass of its own, side by side: one that does not answer (unplugged, hung, at the edge of the
            # Wi-Fi) holds up nobody but itself. In one line it held every screen for its time-out, and the keypad of an
            # alarm came seconds late on the others (2026-12-13).
            for screen in screens:
                self.start_pass(screen, dirty)
            await self.publish_layouts()
            if changed:
                self.notify()

    def alarm_now(self, entity):
        """An alarm's state goes to every screen that has it the moment Home Assistant says it, beside the sync loop: that
        one gathers what changes for a quarter of a second, and a round may wait seconds for a forecast."""
        for inbox, held in list(self.page_values.items()):
            mine = {i: row for i, row in (held.get('urgent') or {}).items() if row[0]['entity'] == entity}
            if mine and inbox in self.page_senders:
                asyncio.ensure_future(self.hurry(inbox, held['rev'], mine, self.ha.states.get(entity) or {}))

    async def hurry(self, inbox, revision, urgent, state):
        try:
            # Home Assistant and this app share a clock.
            late = round((datetime.now(timezone.utc) - datetime.fromisoformat(state.get('last_updated') or state.get('last_changed'))).total_seconds() * 1000)
        except (TypeError, ValueError):
            late = -1
        screen = self.screen(inbox) or {}
        if not screen.get('online'):
            return
        token = i18n.SCREEN.set(i18n.screen_context(screen))
        try:
            with self.drawing(inbox, screen):
                for index, (tile, value) in urgent.items():
                    went = await self.page_senders[inbox].hurry(index, tile, value, revision)
                    if went:
                        LOG.info('Alarm on %s: here after %d ms, its turn %d, made %d, answered %d', screen.get('name') or inbox, late, *went)
        except Exception as error:
            # The sync loop has the same change, and what comes of a screen that does not answer is its to settle.
            LOG.info('An alarm went to %s with the round instead (%s)', screen.get('name') or inbox, type(error).__name__)
        finally:
            i18n.SCREEN.reset(token)

    def start_pass(self, screen, dirty):
        """One screen's pass in a task of its own. While its last one still runs, what changed waits for the next: the
        running one's end wakes the loop again."""
        inbox = screen['id']
        owed = self.owed.pop(inbox, set())
        mine = None if dirty is None or owed is None else set(dirty) | owed
        running = self.passes.get(inbox)
        if running is not None and not running.done():
            self.owed[inbox] = mine
            return
        task = self.passes[inbox] = asyncio.ensure_future(self.screen_pass(screen, mine))

        def over(done):
            if self.passes.get(inbox) is done:
                del self.passes[inbox]
            if done.cancelled():
                return
            if done.exception() is not None:
                LOG.warning('A pass over a screen broke off (%s)', type(done.exception()).__name__)
            elif done.result():
                self.notify()
            if inbox in self.owed:
                self.ha.changed.set()
        task.add_done_callback(over)

    async def screen_pass(self, screen, dirty):
        """Sends one screen what it lacks. True when the editor has something new to show of it."""
        changed = False
        inbox = screen['id']
        before = self.status.get(inbox)
        if not screen['online']:
            self.sent.pop(inbox, None)
            if inbox in self.page_senders: self.page_senders[inbox].disconnected()
            self.status[inbox] = english('addon.status.offline')
            changed = changed or self.status[inbox] != before
            return changed
        try:
            if inbox not in self.layouts:
                sender = self.page_senders.get(inbox)
                previous_protocol = sender.protocol if sender else None
                sender = await self.probe_pages(inbox, screen)
                changed = changed or previous_protocol != sender.protocol
                changed = await self.sync_pending_legacy(inbox, screen, sender, dirty) or changed
                return changed
            now = time.monotonic()
            pings = self.supports_ping(inbox, screen)
            # The screen says it lost the layout (restart, mismatched ping, a state that never came).
            if inbox in self.sent and screen['status'] in RESEND_STATES and now - self.last.get(inbox, 0) >= RESEND_GUARD_SECONDS:
                self.sent.pop(inbox)
                if inbox in self.page_senders: self.page_senders[inbox].disconnected()
            # An answer said so right after a full send; its wait is over (firmware 0.2.49+).
            if inbox in self.retry_at and now >= self.retry_at[inbox]:
                del self.retry_at[inbox]
                self.sent.pop(inbox, None)
            force = now - self.last.get(inbox, 0) >= (FULL_REPEAT_SECONDS if pings else KEEPALIVE_SECONDS)
            if await self.sync_one(inbox, self.layouts[inbox], force, screen, dirty):
                changed = True
            await self.sync_saver(inbox, screen)
            if pings and inbox in self.sent and now - self.pinged.get(inbox, 0) >= KEEPALIVE_SECONDS:
                await self.ping(inbox, screen)
        except Exception as error:
            self.sent.pop(inbox, None)
            if inbox in self.page_senders:
                # An answer that did not come says nothing of what the screen holds (docs/PAGES.md).
                sender = self.page_senders[inbox]
                if isinstance(error, TimeoutError): sender.timed_out()
                else: sender.disconnected()
            self.status[inbox] = english('addon.status.retrying')
            LOG.warning('Retrying screen sync (%s)', type(error).__name__)
            await self.breathe(inbox, screen)
        else:
            self.failed_rounds.pop(inbox, None)
        changed = changed or self.status.get(inbox) != before
        return changed

    async def breathe(self, inbox, screen):
        """The pause after a round that failed: a second, as ever, for a screen that answers late once; twice as long for
        each failure in a row after it, to RETRY_MOST_SECONDS, for one that keeps failing (docs/PAGES.md). It ends at once
        when the screen comes back: its status or its being online is another than when the round failed."""
        failures = self.failed_rounds[inbox] = self.failed_rounds.get(inbox, 0) + 1
        until = time.monotonic() + min(RETRY_MOST_SECONDS, 2 ** min(failures - 1, 10))
        while (left := until - time.monotonic()) > 0:
            await asyncio.sleep(min(1, left))
            now = self.screen(inbox) or {}
            if (now.get('online'), now.get('status')) != (screen.get('online'), screen.get('status')):
                return
