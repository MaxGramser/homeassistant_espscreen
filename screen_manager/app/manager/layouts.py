"""The layouts: what the editor saves, checked against what the screen can draw, and what Home Assistant keeps of it
(docs/PAGES.md)."""
import json
import logging
import time
from collections import Counter

import calls
import ha_catalogue
import page_service
import picture_question
import preview_images
import preview_questions
import text_tile
import todo_feed
from core import (board_of, BUILTIN, CAMERA_DOMAINS, encode, header_items, layout_snapshot, min_firmware, packed_slots, plugin_tile,
    validate_layout)
from i18n import english, t
from layout_migrations import migrate_legacy
from layout_store import LayoutStore
from manager.delivery import KEEPALIVE_SECONDS
from page_layout import (compile_tiles, CompiledLayouts, FORMAT as PAGE_FORMAT, LayoutError, legacy_edit, page_list, validate_document)

LOG = logging.getLogger('screen_manager')


class Layouts:
    def boot_layouts(self):
        self._compiled_records, self._compiled_layouts = None, {}
        self._compiled_store_stamp = object()
        self._migration_metadata = None
        # The layout snapshot each screen's sensor already carries, so it is only written when it changes.
        self.published = {}
        self.store = LayoutStore(self.path, self.record_grid)
        # An app from before Language & region (app 0.2.90): its screens keep the 24 hours they show, until Home Assistant
        # says every screen's own clock setting was 12 hours (resolve_clock_pin). A new install starts on Automatic, and
        # is stored right away so a restart never takes it for an old one.
        if not self.region.stored:
            if self.layouts:
                self.region.clock, self.region.pinned = '24', True
            self.region.save()

    @property
    def layouts(self):
        """Read-only compiled views for existing entity/card helpers, never saved."""
        if not hasattr(self, 'store'):
            return {}
        stamp, records = self.store.snapshot_since(self._compiled_store_stamp)
        if records is None:
            return self._compiled_layouts
        key = {inbox: (record['revision'], record.get('settings')) for inbox, record in records.items()
               if record['format'] == PAGE_FORMAT}
        if key != self._compiled_records:
            self._compiled_layouts = CompiledLayouts(records)
            self._compiled_records = key
        self._compiled_store_stamp = stamp
        return self._compiled_layouts

    def refresh_page_records(self):
        """Online metadata completes pending migrations without a browser Save."""
        before = self.store.records()
        if not any(record['format'] != PAGE_FORMAT for record in before.values()): return before
        metadata = (self._screens_key, self.firmware.profile_names())
        if metadata == self._migration_metadata: return before
        self._migration_metadata = metadata
        after = self.store.retry_migrations()
        if before != after:
            self.ha.changed.set()
            self.notify()
        return after

    def layout_of(self, inbox):
        """The layout a screen's question is about: its own, or that of the editor's Preview while it asks."""
        preview = preview_questions.asking(inbox)
        return preview.layout if preview else self.layouts.get(inbox)

    def preflight_update(self, inbox):
        return page_service.preflight_update(self, inbox=inbox)

    def preflight_pages(self, inbox, record):
        return page_service.preflight_pages(self, inbox=inbox, record=record)

    def preflight_profile(self, data):
        return page_service.preflight_profile(self, data=data)

    def save_pages(self, inbox, data):
        return page_service.save_pages(self, inbox=inbox, data=data)

    def _modules_asked(self, inbox, layout):
        """(firmware, kind) of each tile of the layout that only a screen with a module of its own draws, and that this
        screen's last hello says it lacks: a template tile, a to-do tile, the Call tile."""
        # Judged by what the screen said in its last hello, also while it is away (GitHub #452: an offline screen's features
        # were an empty set, so every template, to-do and call tile asked for a firmware the screen had long had).
        sender = self.page_senders.get(inbox)
        features = sender.known_features() if sender is not None and hasattr(sender, 'known_features') else getattr(sender, 'features', None)
        tiles = layout.get('tiles', [])
        found = []
        # A template tile: a screen whose hello names text_card (module text_card, a full-tier build) draws it.
        if features is not None and text_tile.unsupported(tiles, features):
            found.append((text_tile.FIRMWARE, 'text'))
        # A to-do tile: a screen whose hello names todo_card (module todo, a full-tier build) draws it.
        if features is not None and todo_feed.unsupported(tiles, features):
            found.append((todo_feed.FIRMWARE, 'todo'))
        # The Call tile: a screen whose hello names call (module call, a P4 with a microphone and a speaker) draws it.
        if calls.unsupported(tiles, features):
            found.append((calls.FIRMWARE, 'call'))
        return found

    def needs_firmware(self, inbox, layout, screen=None):
        """Version string the screen must run first, or None when the layout can be sent."""
        needed=min_firmware(layout)
        running = self.firmware_version(inbox, screen) or (0, 0, 0)
        if needed and not (running >= needed):
            return '.'.join(str(part) for part in needed)
        # A tile of a module the screen lacks asks for the firmware that brought the module only while the screen runs
        # an older one; on a newer one its build has no such module (missing_module).
        for firmware, _kind in self._modules_asked(inbox, layout):
            if running < tuple(int(part) for part in firmware.split('.')):
                return firmware
        return None

    def missing_module(self, inbox, layout, screen=None):
        """The kind of tile ('text', 'todo', 'call') a screen with a new enough firmware cannot draw because its build
        has no module for it (GitHub #538: a 4 MB screen builds the lite tier, without the template tile), or None. A
        newer firmware would not help it, so it is told what the tile needs instead (addon.errors.layout.<kind>_not_built)."""
        running = self.firmware_version(inbox, screen) or (0, 0, 0)
        for firmware, kind in self._modules_asked(inbox, layout):
            if running >= tuple(int(part) for part in firmware.split('.')):
                return kind
        return None

    def save(self, inbox, data):
        """What the editor saves for a screen, checked against that screen, and on its way to it. An editor from before
        pages (0.4.31 and older) sends a flat list of tiles, which is kept as the pages it stands for."""
        if isinstance(data, dict) and data.get('format') == PAGE_FORMAT:
            return self.save_pages(inbox, data)
        screens, entities = self.inventory()
        # A page opened before a screen's inbox got a new id still saves to the right screen.
        inbox = self.aliases.get(inbox, inbox)
        screen = next((s for s in screens if s['id'] == inbox), None)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        # Every position on the grid of this screen's pages: two by three on the first boards, whatever a newer screen
        # reports or its profile builds from (Manager.grid_of), and on one that takes another grid the one its saved
        # layout gives it (firmware 0.53.0+). With the pages its firmware takes: eight from 0.18.0, as many as 64 tiles
        # fill before.
        given = self.given_grid(inbox, self.store.get(inbox))
        grid = (given or self.grid_of(screen)).for_firmware(self.firmware_version(inbox, screen))
        layout = validate_layout(data, grid=grid)
        self.check_drawable(inbox, layout, screen)
        self.keep_unsent_settings(inbox, layout, screen, data)
        self.check_turn(screen, layout.get('settings', {}).get('rotation', 0))
        self.keep_unsent_options(inbox, layout)
        # Restored options can widen a tile: an editor without positions packs again with
        # the real widths, and explicit positions are checked once more for overlap.
        if not any(isinstance(tile, dict) and 'slot' in tile for tile in data.get('tiles', [])):
            for tile, slot in zip(layout['tiles'], packed_slots(layout['tiles'], grid)):
                tile['slot'] = slot
        layout = validate_layout(layout, grid=grid)
        self.check_entities(layout, entities)
        self.check_fits(inbox, layout, screen)
        self.keep_flat(inbox, layout, grid, given)

    def check_drawable(self, inbox, layout, screen):
        """ValueError for a tile this screen cannot draw. A board without memory for pictures (a CYD) never will, whatever
        its firmware, so that is said before an update is asked for."""
        if not picture_question.board_boxes(board_of(screen)):
            if any(tile['entity'].split('.')[0] in CAMERA_DOMAINS for tile in layout['tiles']):
                raise ValueError(t('addon.errors.layout.camera_unsupported'))
            # A map is a picture too (app 0.4.33).
            if any((tile.get('options') or {}).get('display') == 'map' for tile in layout['tiles']):
                raise ValueError(t('addon.errors.layout.map_unsupported'))
        needed = self.needs_firmware(inbox, layout, screen)
        if needed:
            raise ValueError(t('addon.errors.layout.firmware_first', version=needed))
        missing = self.missing_module(inbox, layout, screen)
        if missing:
            raise ValueError(t(f'addon.errors.layout.{missing}_not_built'))

    def keep_unsent_settings(self, inbox, layout, screen, data):
        """The settings and the top bar an older editor says nothing about stay as they were."""
        # Settings change through their own call (change_settings). A page from before app 0.2.57 still sends them
        # with the tiles: a screen that owns its settings ignores them, so a stale form never undoes a change
        # made on the screen; other screens keep taking them, as before.
        if self.setting_entities(screen) is not None:
            layout.pop('settings', None)
        kept = self.layouts.get(inbox, {})
        if 'settings' not in layout and 'settings' in kept:
            layout['settings'] = kept['settings'].copy()
        if 'header' not in layout and 'header' in kept:
            layout['header'] = kept['header']
        if 'settings' not in layout:
            return
        settings, sent = layout['settings'], data.get('settings', {})
        # Firmware before the top bar only knows show_clock; it follows the clock item.
        if 'header' in layout:
            settings['show_clock'] = any(item['type'] == 'clock' for item in layout['header']['items'])
        for key, default in (('swipe_pages', False), ('rotation', 0)):
            if key not in sent:
                settings[key] = kept.get('settings', {}).get(key, default)

    def keep_unsent_options(self, inbox, layout):
        """A page from before an option existed sends its tiles without it. It never sends an entity twice (a navigation
        tile from firmware 0.2.65, any entity from 0.16.0), so a copy keeps exactly what it was sent with."""
        kept = self.layouts.get(inbox, {}).get('tiles', [])
        before, after = (Counter(tile['entity'] for tile in tiles) for tiles in (kept, layout['tiles']))
        options_of = {tile['entity']: tile['options'] for tile in kept
                      if 'options' in tile and before[tile['entity']] == 1 and after[tile['entity']] == 1}
        for tile in layout['tiles']:
            options = options_of.get(tile['entity'])
            if options is None:
                continue
            if 'options' not in tile:
                tile['options'] = options.copy()
                continue
            for key in ('background', 'icon', 'controls'):
                if key not in tile['options'] and key in options:
                    tile['options'][key] = options[key]

    def check_entities(self, layout, entities):
        """ValueError for a tile or an item of the top bar whose entity Home Assistant no longer has."""
        known = {entity['id'] for entity in entities} | set(BUILTIN)
        if any(tile['entity'] not in known and not plugin_tile(tile['entity']) for tile in layout['tiles']):
            raise ValueError(t('addon.errors.layout.entity_gone'))
        if any(item['type'] == 'entity' and item['entity'] not in known and item['entity'] not in self.ha.states for item in header_items(layout)):
            raise ValueError(t('addon.errors.top_bar.entity_gone'))

    def check_fits(self, inbox, layout, screen):
        """The screen takes the layout in one message of at most 4096 bytes, which lists every tile's entity id: 48 tiles
        with long ids can pass every other rule and still never reach the screen (app 0.2.78)."""
        try:
            encode(self.layout_message(inbox, layout, screen))
        except ValueError:
            raise ValueError(t('addon.errors.layout.ids_too_long')) from None

    def keep_flat(self, inbox, layout, grid, given):
        """A flat layout kept as pages, and the screen's next delivery started."""
        previous = self.store.get(inbox)
        if previous and previous['format'] != PAGE_FORMAT:
            raise LayoutError(t('addon.errors.pages.migration_pending'))
        document = legacy_edit(previous, layout) if previous else migrate_legacy(layout, grid)['layout']
        self.store.save(inbox, document, previous['revision'] if previous else None, settings=layout.get('settings'), grid=given)
        self.sent.pop(inbox, None)
        self.status[inbox] = english('addon.status.saved')
        self.history_wake.set()
        self.ha.changed.set()
        self.notify()

    async def check_supported(self, inbox, data):
        """Refuse a tile setting Home Assistant doesn't support for its entity, before saving (app 0.2.67): On / off on a
        speaker that can't turn on and off, a small slider on a light without brightness. A setting a tile already has
        stays, and nothing is refused while Home Assistant can't say."""
        capabilities = getattr(self.ha, 'capabilities', None)
        if capabilities is None:
            return
        inbox = self.aliases.get(inbox, inbox)
        screen = self.screen(inbox)
        if isinstance(data, dict) and data.get('format') == PAGE_FORMAT:
            grid = self.chosen_grid(inbox, data) or self.layout_grid(inbox, screen)
            document = validate_document(data.get('layout'), grid)
            layout = {'title': document['title'], 'tiles': compile_tiles(document, grid)}
        else:
            layout = validate_layout(data, grid=self.layout_grid(inbox, screen) if screen else None)
        # An entity may stand on several tiles (firmware 0.16.0+): a setting one of its tiles already has passes.
        before = {}
        for tile in self.layouts.get(inbox, {}).get('tiles', []):
            before.setdefault(tile['entity'], []).append(tile)
        for tile in layout['tiles']:
            copies = before.get(tile['entity'], [])
            if tile['entity'] in BUILTIN or not tile.get('options') or any(copy.get('options') == tile['options'] for copy in copies):
                continue
            previous = copies[0] if copies else None
            name = tile.get('name') or self.ha.states.get(tile['entity'], {}).get('attributes', {}).get('friendly_name') or tile['entity']
            found = ha_catalogue.unsupported(tile, previous, await capabilities(tile['entity']))
            if found:
                raise ValueError(ha_catalogue.refusal(tile['entity'], name, *found))
            # Perform action (app 0.2.67): an action Home Assistant offers for the entity, with its required fields.
            action = tile['options'].get('action')
            if tile['options'].get('tap') == 'action' and action != ((previous or {}).get('options') or {}).get('action'):
                problem = ha_catalogue.action_problem(tile['entity'], name, action, self.ha.states.get(tile['entity']),
                                                      await self.ha.entity_actions(tile['entity']), self.ha.services)
                if problem:
                    raise ValueError(problem)

    def layout_tiles(self, inbox):
        """The tiles of a screen's saved layout; for a firmware preview of the editor (preview_images.inbox_of), the tiles
        of the layout it compiled, by its revision, or of the last one compiled."""
        if preview_images.is_preview(inbox):
            return self.preview_layouts.get(preview_images.revision_of(inbox), self.preview_tiles)
        return self.layouts.get(inbox, {}).get('tiles', [])

    async def publish_layouts(self):
        """Each screen's layout as a sensor in Home Assistant, so an assistant can read what is where.
        Published again after every change and after a reconnect; a state made this way is gone once
        Home Assistant restarts. A screen that is offline keeps its layout, so it has its sensor too (node_of)."""
        for screen in self.screens():
            inbox = self.aliases.get(screen['id'], screen['id'])
            layout = self.layouts.get(inbox)
            node = self.node_of(screen) if layout else None
            if not node:
                continue
            snapshot = layout_snapshot({**screen, 'node': node}, layout, self.layout_grid(inbox, screen).for_firmware(self.firmware_version(inbox, screen)),
                                       page_list(self.store.get(inbox)))
            if self.published.get(inbox) == snapshot:
                continue
            try:
                await self.ha.set_state('sensor.esp_screens_' + node.replace('-', '_'), len(snapshot['tiles']),
                                        {'friendly_name': f"{screen['name']} tiles", 'icon': 'mdi:view-dashboard-outline', **snapshot})
                self.published[inbox] = snapshot
            except Exception as error:
                LOG.warning('Publishing the layout of %s failed (%s)', screen['name'], type(error).__name__)

    async def sync_pending_legacy(self, inbox, screen, sender, dirty):
        """Keep a readable pending record working on verified old firmware.

        This recovery boundary is used only while migration is pending. It
        neither changes the original payload nor guesses an unreadable layout.
        New firmware deliberately has no legacy decoder.
        """
        record = self.store.get(inbox)
        if sender.protocol != 1 or not record or record['format'] != 'legacy-v1': return False
        grid = self.verified_grid(inbox)
        if grid is None: return False
        try:
            layout = validate_layout(json.loads(record['payload']), stored=True, grid=grid)
        except (ValueError, TypeError, KeyError, AttributeError):
            return False
        force = time.monotonic() - self.last.get(inbox, 0) >= KEEPALIVE_SECONDS
        return await self.sync_one(inbox, layout, force=force, screen=screen, dirty=dirty)
