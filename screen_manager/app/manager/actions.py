"""What a finger or a plugin on a screen asks of the app: a button's actions, a tile's, a plugin's, a step of the board
(docs/BUTTON.md, docs/SIGNALS.md, docs/BOARD_STEPS.md)."""
import contextlib
import logging

import board_steps
import button as button_tile
import core
import plugin_pictures
import preview_images
import preview_questions
import signals
from core import (board_of, ENTITY_REPEAT_MIN_FIRMWARE, event_page_ids, match_screen, PAGE_TILE_REPEAT_MIN_FIRMWARE, run_tile_event,
    SHAPES, TILE_EVENTS, TILE_RESULT_EVENT)
from i18n import t
from page_layout import FORMAT as PAGE_FORMAT, page_list, replace_tiles

LOG = logging.getLogger('screen_manager')


class Actions:
    def boot_actions(self):
        # What people said of their screens' own steps (docs/BOARD_STEPS.md): later, or done where a screen cannot tell.
        self.board_steps = board_steps.BoardSteps(self.path.parent)
        # What Zoom and the plugins tell automations, and do for them (docs/SIGNALS.md).
        self.signals = signals.Signals(lambda *said: self.ha.fire(*said), self.screens, lambda: self.plugins.signal_sources() if core.plugins_enabled() else ())
        self.signals.add(self.zoom_source())

    async def signal_loop(self):
        """The actions automations ask of Zoom and of the plugins, one after another (docs/SIGNALS.md)."""
        while True:
            request = await self.ha.signal_requests.get()
            try:
                await self.signals.do(request)
            except Exception as error:   # one automation's action never stops the app
                LOG.warning('Signals: an action failed (%s)', type(error).__name__)

    async def plugin_loop(self):
        """Answer the plugins on the screens (docs/PLUGINS.md): a Home Assistant command their manifest names."""
        while True:
            request = await self.ha.plugin_requests.get()
            try:
                await self.plugins.answer(request)
            except Exception as error:   # one plugin's question never stops the app
                LOG.info('A plugin question went unanswered (%s)', type(error).__name__)

    async def button_loop(self):
        """Take a press of a button, or of a tile with a press of its own (button.EVENT), and run the action it keeps."""
        while True:
            request = await self.ha.button_requests.get()
            try:
                await self.answer_button(request)
            except Exception as error:   # one press never ends the app
                LOG.info('A button did not run its action (%s)', type(error).__name__)

    async def answer_button(self, request):
        """One press: from the screen of this inbox in the session it holds now, on a tile of the layout it holds that has one
        (its key is the tile's slot), so a stale press or a made-up event runs nothing it was not given."""
        if not isinstance(request, dict) or request.get('press') not in button_tile.PRESSES:
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        screen = self.screen(inbox) if isinstance(inbox, str) else None
        sender = self.page_senders.get(inbox)
        if not preview_questions.asking(inbox) and (not screen or not sender or not sender.session or request.get('session') != sender.session):
            return
        try:
            slot = int(request.get('key'))
        except (TypeError, ValueError):
            return
        flat = self.layout_of(inbox) or {}
        tile = next((t for t in flat.get('tiles', ()) if t.get('slot') == slot and (t.get('options') or {}).get('button')), None)
        press = tile['options']['button'].get(request['press']) if tile else None
        call = button_tile.call(press)
        if not call:
            return
        domain, service, data, target = call
        if target:
            data = {**data, **target}
        LOG.info('Press on %s on %s: %s.%s', tile.get('name') or tile['entity'], screen.get('name', inbox), domain, service)
        await self.ha.call_service(domain, service, data)

    def plugin_home(self, inbox):
        """The screen whose plugins an inbox runs: the one a preview shows for a preview, else the screen itself."""
        return self.preview_screens.get(preview_images.revision_of(inbox)) if preview_images.is_preview(inbox) else inbox

    def plugin_place(self, inbox, screen, question):
        """(manifest entry, the manifest's tile, card, popup or screensaver, of_entity) of a plugin's question: of_entity says
        whether its card or step shows an entity whose Home Assistant pictures it may have (None for a tile: its manifest
        says). (None, None, False) for a plugin or place this screen does not run."""
        owner = question.owner
        placed, home = self.layout_tiles(inbox), self.plugin_home(inbox)
        if owner.kind == 'plugin_saver':
            entry, kind = self.plugins.saver_kinds(home).get(owner.key, (None, None))
            chosen = ((self.saver_choice(screen).get('plugins') or {}).get(owner.key) or {}).get('entity', '')
            return entry, kind, bool(owner.of) and owner.of == chosen
        parts = core.plugin_tile(owner.key)
        if not parts:
            return None, None, False
        if owner.kind == 'plugin_card':
            entry = self.plugins.known(parts[0], home) if self.plugins.store.get(home, parts[0]) else None
            of = bool(owner.of) and any(owner.of in (t['entity'], (t.get('options') or {}).get('plugin_entity')) for t in placed)
            kind = entry.card(parts[1]) if entry else None
            # A popup's places (plugin API 0.27) ask as a card's do; a popup is shown for no entity, so only the hosts of
            # permissions.network.
            return entry, kind, False if (kind or {}).get('popup') else of
        if not (0 <= owner.index < len(placed) and placed[owner.index]['entity'] == owner.key):
            return None, None, False
        entry = self.plugins.known(parts[0], home)
        return entry, (entry.tile(parts[1]) if entry else None), None

    def plugin_picture_refused(self, inbox, screen, question, source):
        """Why a plugin's place may not show `source`, as a sentence for the log; None when it may (plugin_pictures)."""
        entry, kind, of = self.plugin_place(inbox, screen, question)
        return plugin_pictures.refused_source(source, len(question.sources), entry.manifest if entry else None, kind, of)

    async def plugin_picture(self, inbox, screen, question, source):
        """The bytes of a plugin place's address (`url`, `ha`) or of its entity's own picture (`entity`), or None."""
        entry, kind, of = self.plugin_place(inbox, screen, question)
        if not entry:
            return None
        if source.kind == 'entity':
            picture = ((self.ha.states.get(source.ref) or {}).get('attributes') or {}).get('entity_picture') or ''
            try:
                return await self.ha.entity_picture(picture) if picture else None
            except Exception as error:  # noqa: BLE001 - an entity without a picture that can be had
                LOG.info('No picture for %s (%s)', source.ref, type(error).__name__)
                return None
        return await self.plugins.pictures.fetch(source.text, entry.manifest, kind, of)

    async def tile_event(self, event_type, data):
        """One tile event: the screen it names, the changed layout, saved and pushed like the editor does. Returns the
        screen and the tile the event acted on (None for an order)."""
        screen = match_screen(self.screens(), data.get('screen'), self.layouts)
        inbox = self.aliases.get(screen['id'], screen['id'])
        # Firmware 0.2.65+ takes a navigation tile on several pages, 0.16.0+ any entity on several tiles; an older
        # screen keeps one per page a navigation tile goes to, and one of everything else.
        firmware = self.firmware_version(inbox, screen) or (0, 0, 0)
        for _ in range(3):
            # check_supported waits on Home Assistant for the capabilities of the entity. A save of the editor's that lands
            # meanwhile makes a new revision, and a layout laid over the one before it would undo that save without a
            # word: start again from what is there now. Two saves in a row within one wait is as rare as it gets.
            before = self.store.get(inbox)   # a copy of the record as stored: a save meanwhile shows as another one
            # A page named by its id (the sensor's page_list) becomes its number of this moment, for the rules below.
            named = event_page_ids(data, [page_id for page_id, _ in page_list(before)])
            layout, tile = run_tile_event(self.layouts.get(inbox) or {'title': screen['name'], 'tiles': []}, TILE_EVENTS[event_type], named,
                                          firmware >= PAGE_TILE_REPEAT_MIN_FIRMWARE, self.layout_grid(inbox, screen).for_firmware(firmware),
                                          firmware >= ENTITY_REPEAT_MIN_FIRMWARE)
            await self.check_supported(inbox, layout)
            if self.store.get(inbox) == before:
                break
        record = self.store.get(inbox)
        if record and record['format'] == PAGE_FORMAT:
            self.save_pages(inbox, {'format': PAGE_FORMAT, 'revision': record['revision'], 'layout': replace_tiles(record, layout)})
        else:
            self.save(inbox, layout)
        return screen, tile

    async def tile_loop(self):
        """Tile events (app 0.2.51+) in arrival order, apart from the sync loop, which can be busy for a
        while. Every event gets an answer, so whoever fired it knows what happened."""
        queue = getattr(self.ha, 'tile_events', None)
        while queue is not None:
            event_type, data = await queue.get()
            answer = {'event': event_type, 'screen': data.get('screen') or '', 'entity': data.get('entity') or ''}
            try:
                screen, tile = await self.tile_event(event_type, data)
                answer.update(ok=True, screen=screen['name'])
                if tile is not None and 'slot' in tile:
                    # Which tile it was, which matters for a navigation tile that is on several pages (app 0.2.78).
                    inbox = self.aliases.get(screen['id'], screen['id'])
                    answer.update(page=self.layout_grid(inbox, screen).page_of(tile['slot']) + 1, slot=tile['slot'])
                LOG.info('%s: %s on %s', event_type, answer['entity'] or 'order', screen['name'])
                await self.publish_layouts()
            except Exception as error:
                answer.update(ok=False, error=str(error) if isinstance(error, ValueError) else type(error).__name__)
                LOG.warning('%s refused: %s', event_type, answer['error'])
            try:
                await self.ha.fire(TILE_RESULT_EVENT, answer)
            except Exception as error:
                LOG.warning('%s: no answer sent (%s)', event_type, type(error).__name__)

    def steps_of_screen(self, screen):
        """The own steps of a screen's board (docs/BOARD_STEPS.md, boards.yaml `steps`), each with its state for this
        screen: what its hello says it sees done, and what a person said. Empty for a board without steps."""
        steps = (SHAPES.get(board_of(screen), {}).get('catalog') or {}).get('steps')
        if not steps:
            return []
        sender = self.page_senders.get(self.aliases.get(screen.get('id'), screen.get('id')))
        return board_steps.view(steps, getattr(sender, 'steps', None), self.board_steps.of(screen.get('id')))

    async def ask_steps(self, inbox):
        """A screen's own steps, asked of the screen this moment: the page of a step waits for it, as for a chip that
        just got its firmware and now answers the screen. A screen that does not answer keeps what it said last."""
        inbox = self.aliases.get(inbox, inbox)
        screen = self.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        with contextlib.suppress(Exception):
            if self.sent.get(inbox):
                await self.ping(inbox, screen)
            elif self.answers(inbox, screen):
                # A screen that has no layout yet (it was installed a minute ago, which is when New screen asks) has
                # no session to ping in: it is asked with a hello, which no delivery is using.
                await self.page_sender(inbox, screen).probe(empty=inbox not in self.layouts)
        return self.steps_of_screen(screen)

    def answer_step(self, inbox, step, said):
        """A person's word for a step of this screen: 'later', 'done' where the screen cannot see it, '' to take it back."""
        inbox = self.aliases.get(inbox, inbox)
        screen = self.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        steps = (SHAPES.get(board_of(screen), {}).get('catalog') or {}).get('steps')
        try:
            self.board_steps.answer(steps, inbox, step, said)
        except ValueError:
            raise ValueError(t('addon.errors.steps.request')) from None
        return self.steps_of_screen(screen)
