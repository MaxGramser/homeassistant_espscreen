"""Page save and delivery policy, separate from HTTP and HA event routing.

The manager argument supplies discovery, formatting, storage and notification
services. This module owns capability gates and commit-before-delivery order;
it does not import the server or keep another copy of a page document.
"""
import button as button_tile
import functools
import time
import picture_question
import page_delivery
import energy_history
from doorbell import FEATURE as DOORBELL_FEATURE, with_missed
from core import sections_drawn, has_module, bar_cards, bar_entities, plugin_tile, BAR_CARDS_FEATURE, BUILTIN, FIRMWARE_MAX_TILES, CAMERA_DOMAINS, FREE_PAGES_MIN_FIRMWARE, board_of, firmware_features, page_target, sizes_on, state_message, version_text
from i18n import t, shown, english
from page_layout import (FORMAT as PAGE_FORMAT, SECTION_SUMMARY_BYTES, GridAdaptationRequired, LayoutError, bar_items, compile_tiles, sections_of,
                         grid_of_record, grown, legacy_projection, screen_grid_of_record, validate_document, without_sections)


def preflight_update(manager, inbox):
    """Do not install firmware that cannot use this screen's saved data."""
    inbox = manager.aliases.get(inbox, inbox)
    record = manager.store.retry_migrations().get(inbox)
    if record is None: return  # A newly installed screen has no saved layout yet.
    if record['format'] != PAGE_FORMAT:
        raise LayoutError(t('addon.errors.pages.migration_pending'))
    grid = manager.record_grid(inbox, record)
    if grid is None or grid != grid_of_record(record):
        raise GridAdaptationRequired(t('addon.errors.pages.adaptation'))
    validate_document(record['layout'], grid)
    manager.preflight_pages(inbox, record)


def preflight_pages(manager, inbox, record):
    """Bound immutable options and current values before save or install."""
    flat = compile_tiles(record['layout'], grid_of_record(record))
    values = [state_message(i, tile, manager.ha.states) for i, tile in enumerate(flat)]
    bars = [manager.header_message({'header': {'items': bar_items(page)}})['items'] for page in record['layout']['pages']]
    try: page_delivery.prepare(inbox, record, manager.page_region(inbox), values, bars)
    except page_delivery.Refused as error: raise LayoutError(shown(error.message)) from error


def preflight_profile(manager, data):
    if not isinstance(data, dict) or data.get('action') != 'install': return
    profiles = manager.firmware.profile_names()
    for screen in manager.screens():
        profile, _ = manager.updates.resolve(screen, profiles)
        if profile and profile == data.get('file'):
            manager.preflight_update(screen['id'])


def save_pages(manager, inbox, data):
    """Commit a validated page document before any delivery is scheduled."""
    if not isinstance(data, dict) or set(data) - {'format', 'layout', 'revision', 'workspace', 'adaptation'} or data.get('format') != PAGE_FORMAT:
        raise LayoutError(t('addon.errors.editor_reload'))
    inbox = manager.aliases.get(inbox, inbox)
    screen = manager.screen(inbox)
    if screen is None: raise LayoutError(t('addon.errors.not_paired'))
    return Saving(manager, inbox, screen, data).save()


class Saving:
    """One save: the grid it is laid out on, everything this screen has to be able to take, and only then the store."""

    def __init__(self, manager, inbox, screen, data):
        self.manager, self.inbox, self.screen, self.data = manager, inbox, screen, data
        self.previous = manager.store.get(inbox)
        # The layout this screen has, when it is one of pages already; older ones have no grid or top bar of their own.
        self.kept = self.previous if self.previous and self.previous['format'] == PAGE_FORMAT else None
        self.adaptation = data.get('adaptation')

    @property
    def upright(self):
        """The way the screen is to hang, when the save turns it (app 0.4.85), else None."""
        return self.adaptation.get('upright') if isinstance(self.adaptation, dict) else None

    def save(self):
        manager, inbox = self.manager, self.inbox
        self.grid = self.layout_grid()
        document = validate_document(self.data.get('layout'), self.grid)
        # A screen whose board draws no sections keeps none: the tiles stay where they stand. The editor holds a draft to
        # the same (stores/document.ts held), so this only meets a layout that came another way.
        if not has_module(self.screen, 'sections'):
            document = without_sections(document)
        self.document = document
        candidate = {'format': PAGE_FORMAT, 'sourceGrid': {'columns': self.grid.columns, 'rows': self.grid.rows}, 'layout': document}
        self.sender = manager.page_sender(inbox, self.screen)
        self.check_protocol(candidate)
        self.flat = legacy_projection(candidate, require_representable=False)
        self.check_sizes()
        self.check_counts()
        self.check_pictures()
        self.check_firmware()
        self.check_entities()
        # Configuration options, including explicit actions, must fit before a durable save. Delivery checks the full
        # refreshed state again because forecasts, history and HA attributes can change independently.
        manager.preflight_pages(inbox, candidate)
        record = manager.store.save(inbox, document, self.data.get('revision'), self.data.get('workspace'),
                                    adapt_grid=self.adaptation is not None, grid=self.grid)
        self.saved()
        return record

    def saved(self):
        """The next round of deliveries brings it to the screen."""
        manager = self.manager
        if self.upright is not None:
            manager.hangs.set(self.screen.get('device_id'), 'portrait' if self.upright else 'landscape',
                              manager.built_as(self.screen).get('rotation'))
        manager.sent.pop(self.inbox, None)
        manager.status[self.inbox] = 'Saved, waiting for screen'
        manager.history_wake.set()
        manager.ha.changed.set()
        manager.notify()

    def layout_grid(self):
        """The grid the document is laid out on: the screen's own, or the one the save changes it to (`adaptation`)."""
        manager, inbox = self.manager, self.inbox
        grid = manager.record_grid(inbox, self.previous) or (screen_grid_of_record(self.kept) if self.kept else None)
        if grid is None: raise LayoutError(t('addon.errors.pages.source_grid'))
        if self.adaptation is None:
            return grid
        # A screen that takes another grid (firmware 0.53.0+) takes any its glass holds now: the editor's own choice of
        # columns and rows, which the layout carries to the screen. Any other screen only follows its own grid.
        chosen = manager.chosen_grid(inbox, self.data)
        grid = chosen or grid
        expected = {'from': self.previous.get('sourceGrid') if self.previous else None, 'to': {'columns': grid.columns, 'rows': grid.rows}}
        # Standing up or lying down with it: only on a screen whose glass turns, and then on that way's grid.
        if chosen is not None and isinstance(self.adaptation, dict) and 'upright' in self.adaptation:
            expected['upright'] = self.adaptation['upright']
        if not self.kept or self.adaptation != expected or manager.verified_grid(inbox) is None:
            raise GridAdaptationRequired(t('addon.errors.pages.adaptation'))
        return grid

    # ----- What this screen can take

    def check_protocol(self, candidate):
        """An existing v2-only document survives disconnects and downgrades. Introducing new-only features first requires
        proof from the board."""
        sender = self.sender
        protocol = (sender.protocol if sender.protocol is not None else sender.last_protocol) if sender else None
        if protocol == 2 or (self.kept and not fits_the_old_protocol(self.kept)):
            return
        if not fits_the_old_protocol(candidate):
            raise LayoutError(t('editor.pages.update_notice'))

    def check_sizes(self):
        """Every size but the three every screen takes needs the screen to have said it takes it: tall and square (0.3.1),
        a span such as 3x2 (firmware 0.19.0)."""
        sender = self.sender
        required = {tile.get('options', {}).get('size', 'single') for tile in self.flat['tiles']} - {'single', 'wide', 'full'}
        supported = getattr(sender, 'tile_sizes' if sender.protocol is not None else 'last_tile_sizes', set()) if sender else set()
        # A screen that takes other grids (firmware 0.53.0+) takes the sizes of the grid the layout is laid out on.
        if sender and (getattr(sender, 'grids', None) or getattr(sender, 'last_grids', None)):
            supported = sizes_on(self.grid)
        if not required <= supported:
            raise LayoutError(t('addon.errors.pages.update_tall'))

    def check_counts(self):
        """Tiles and pages. The memory the screen has for its tiles (firmware 0.34.0+, its hello) is a warning, not a rule
        (app 0.4.61): the editor asks before a tile takes a layout past it, and a save always goes through. A screen
        measured far less room than the bench screens it was priced on (GitHub #157), and a screen protects itself anyway:
        its tiles turn plainer when it runs short, and a layout it can't take whole it turns down (docs/TILE_MEMORY.md)."""
        features = firmware_features(self.manager.firmware_version(self.inbox, self.screen), self.grid)
        if len(self.flat['tiles']) > features['tile_limit']:
            raise LayoutError(t('addon.errors.layout.tiles_max', n=features['tile_limit']))
        # More pages than 64 tiles fill needs firmware 0.18.0, and a screen that said so in its hello has it.
        if len(self.document['pages']) > features['page_limit'] and not (self.sender and self.sender.free_pages):
            raise LayoutError(t('addon.errors.layout.firmware_first', version=version_text(FREE_PAGES_MIN_FIRMWARE)))

    def check_pictures(self):
        """A camera and a map (app 0.4.33) are pictures: not on a board without room for them."""
        if picture_question.board_boxes(board_of(self.screen)):
            return
        if any(tile['entity'].split('.')[0] in CAMERA_DOMAINS for tile in self.flat['tiles']):
            raise LayoutError(t('addon.errors.layout.camera_unsupported'))
        if any((tile.get('options') or {}).get('display') == 'map' for tile in self.flat['tiles']):
            raise LayoutError(t('addon.errors.layout.map_unsupported'))

    def check_firmware(self):
        needed = self.manager.needs_firmware(self.inbox, self.flat, self.screen)
        if needed: raise LayoutError(t('addon.errors.layout.firmware_first', version=needed))
        # A tile whose module this screen's build lacks: no firmware brings it, the board does (GitHub #538).
        missing = self.manager.missing_module(self.inbox, self.flat, self.screen)
        if missing: raise LayoutError(t(f'addon.errors.layout.{missing}_not_built'))

    def check_entities(self):
        """An entity Home Assistant no longer has stays where it was, and comes nowhere new."""
        manager = self.manager
        known = {e['id'] for e in manager.inventory()[1]} | set(BUILTIN)
        there = {tile['entity'] for tile in manager.layouts.get(self.inbox, {}).get('tiles', [])}
        # A plugin's tile has no entity behind it: a plugin the screen lacks draws a placeholder, never an error.
        if any(entity not in known and entity not in there and not page_target(entity) and not plugin_tile(entity)
               for entity in (tile['entity'] for tile in self.flat['tiles'])):
            raise LayoutError(t('addon.errors.layout.entity_gone'))
        in_bar = bar_entity_ids(self.kept['layout']) if self.kept else set()
        if bar_entity_ids(self.document) - known - set(manager.ha.states) - in_bar:
            raise LayoutError(t('addon.errors.top_bar.entity_gone'))


def fits_the_old_protocol(record):
    try: legacy_projection(record)
    except LayoutError: return False
    return True


def bar_entity_ids(layout):
    """The entities in the top bars of a layout."""
    return {item['entity'] for page in layout['pages'] for item in bar_items(page) if item['type'] == 'entity'}


def grow_record(manager, inbox, record):
    """The saved layout on the grid the screen now reports, when that grid only grew; else the record as it was.

    Only the screen's own report counts: a board's catalog grid may be newer than the firmware still on the screen."""
    grid = manager.reported_grid(inbox)
    if grid is None or grid == grid_of_record(record):
        return record
    # A screen that takes the layout's grid is given it (firmware 0.53.0+): what it reports now is only what it had.
    source = record['sourceGrid']
    if manager.takes_grid(inbox, source['columns'], source['rows']) is not None:
        return record
    try:
        layout = grown(record['layout'], grid_of_record(record), grid)
        if layout is None: return record
        record = manager.store.save(inbox, layout, record['revision'], adapt_grid=True)
    except LayoutError:
        return record
    manager.sent.pop(inbox, None)
    manager.notify()
    return record


def section_sums(manager, layout):
    """Each page's section summaries (docs/PAGES.md "Sections"): the state of the entity a section names, in the words
    and units the top bar gives it (header_bar), or empty; a page without sections has none."""
    out = []
    for page in layout['pages']:
        texts = []
        for section in sections_of(page):
            text = ''
            if section.get('summary'):
                text = manager.summary_text(section['summary'])
            texts.append(text.encode()[:SECTION_SUMMARY_BYTES].decode('utf8', 'ignore'))
        out.append(texts)
    return out


def alarm_tiles(manager, inbox, placed, sender, features):
    """The tiles without a cell a screen gets for the alarms it opens by itself when they go off and has on no tile
    (alarm_screens, docs/ALARM_PANEL.md), after `placed`, as many as its tile ceiling leaves room for. Only to a screen
    that takes such tiles (BAR_CARDS_FEATURE); an older one wakes only for a panel on one of its tiles."""
    choices = getattr(manager, 'alarm_screens', None)
    if choices is None or BAR_CARDS_FEATURE not in features:
        return []
    most = (getattr(sender, 'max_tiles', None) or getattr(sender, 'last_max_tiles', None) or FIRMWARE_MAX_TILES) - len(placed)
    return choices.tiles(inbox, manager.ha.states, placed)[:max(0, most)]


def top_bar_tiles(record, tiles, sender, features):
    """The tiles of the top bar a screen gets (core.BAR_CARDS_FEATURE): to one whose hello names them, a tile without a
    cell for each entity in a top bar that is on no tile, after `tiles`, as many as its tile ceiling leaves room for. An
    entity past the ceiling keeps its item, which then opens nothing."""
    if BAR_CARDS_FEATURE not in features:
        return []
    most = (getattr(sender, 'max_tiles', None) or getattr(sender, 'last_max_tiles', None) or FIRMWARE_MAX_TILES) - len(tiles)
    return [{'entity': entity, 'name': '', 'bar': True} for entity in bar_entities(record['layout']['pages'], tiles)][:max(0, most)]


async def sync_pages(manager, inbox, record, screen, dirty=None, force=False, context=None):
    """One round of a screen's pages: True when something changed on it, or a newer save waits."""
    record = grow_record(manager, inbox, record)
    grid = manager.record_grid(inbox, record)
    if grid is None or grid != grid_of_record(record):
        manager.status[inbox] = english('addon.errors.pages.adaptation')
        return False
    return await Round(manager, inbox, record, manager.page_sender(inbox, screen), context).run(dirty, force)


class Round:
    """The messages of a screen's tiles and top bars, those that did not change taken from the round before, and their
    delivery. `context` is what the drawing depends on beside the states; `dirty` the entities that changed."""

    def __init__(self, manager, inbox, record, sender, context):
        self.manager, self.inbox, self.record, self.sender, self.context = manager, inbox, record, sender, context
        self.pages, self.revision, self.grid = record['layout']['pages'], record['revision'], grid_of_record(record)
        # What its hello said it takes (app 0.4.32), and a light group's lamps (firmware 0.3.9+): the first hello of a
        # delivery can change either.
        self.lamps, self.features = self.taken()
        self.place_tiles()

    def taken(self):
        return getattr(self.sender, 'group_lamps', False), frozenset(getattr(self.sender, 'features', ()) or ())

    def place_tiles(self):
        """The layout's tiles, then those without a cell: of the top bar, and of the alarms this screen wakes for. An
        alarm's choices from the Events page (alarm_screens), its code length and whether this screen wakes for it, go
        with every tile of it."""
        tiles, choices = self.manager.layouts[self.inbox]['tiles'], getattr(self.manager, 'alarm_screens', None)
        bar = top_bar_tiles(self.record, tiles, self.sender, self.features)
        alarms = alarm_tiles(self.manager, self.inbox, tiles + bar, self.sender, self.features)
        self.alarm_key, self.marks = None, None
        if choices:
            tiles, bar = ([choices.with_options(tile, self.inbox) for tile in each] for each in (tiles, bar))
            self.alarm_key = choices.key()
        self.bar = bar + alarms
        # A button to a screen that does not draw buttons is the Go to page tile it can be (button.for_screen).
        self.tiles = [button_tile.for_screen(tile, self.features) for tile in tiles] + self.bar
        if choices:
            # What of those choices this screen's tiles carry, in the layout's fingerprint (page_delivery.configuration).
            alarmed = sorted({tile['entity'] for tile in self.tiles if tile['entity'].startswith('alarm_control_panel.')})
            self.marks = {entity: options for entity in alarmed if (options := choices.options(entity, self.inbox))} or None

    async def run(self, dirty, force):
        manager, inbox = self.manager, self.inbox
        # A doorbell's missed ring (docs/DOORBELL.md) first in every page's bar, for a screen that draws doorbells.
        self.missed = manager.doorbells.bar_item() if DOORBELL_FEATURE in self.features and hasattr(manager, 'doorbells') else None
        # The last round's values count only while the screen is known to have them (manager.sent). What changed while it was
        # offline, or in a round that failed, is in no later round's `dirty`: kept, they told a screen that came back of then.
        self.before, self.dirty = manager.page_values.get(inbox) if inbox in manager.sent else None, dirty
        self.full = force or dirty is None or not self.before or not self.drawn_the_same()
        self.dependencies = [bar_entity_ids({'pages': [page]}) for page in self.pages] if self.full else self.before['dependencies']
        values = [await self.value(i, tile) for i, tile in enumerate(self.tiles)]
        return await self.deliver(values, self.bars())

    def key(self):
        """What every message of a round was made for: another one, and every message is made anew."""
        return {'revision': self.revision, 'context': self.context, 'lamps': self.lamps, 'features': self.features,
                'bar': self.bar, 'alarms': self.alarm_key}

    def drawn_the_same(self):
        return all(self.before.get(what) == value for what, value in self.key().items())

    # ----- The messages

    def tile_message(self, i, tile):
        return self.manager.tile_message(i, tile, lamps=self.lamps, features=self.features, inbox=self.inbox, grid=self.grid)

    async def value(self, i, tile):
        return self.before['values'][i] if not self.full and self.unchanged(i, tile) else await self.tile_message(i, tile)

    def unchanged(self, i, tile):
        """Whether a tile keeps the message it has: nothing it shows changed, or only sensors, and it waits for its beat
        (value_pace.py, GitHub #539)."""
        manager, shows = self.manager, {tile['entity'], *self.manager.related_entities(tile, self.inbox)}
        return (self.dirty.isdisjoint(shows) and not self.due(tile)) or manager.paced((self.inbox, i), shows, self.dirty)

    def due(self, tile):
        """Whether what the app fetches for a tile (a forecast, events, tasks, energy) is old enough to fetch again."""
        manager, domain = self.manager, tile['entity'].split('.')[0]
        if domain == 'weather':
            return manager.forecast_due(tile['entity'])
        if domain == 'calendar':
            return manager.calendar_due(tile)
        if domain == 'todo':
            return manager.todo_due(tile)
        return tile['entity'] in energy_history.TILES and manager.energy_due(tile)

    def bars(self):
        """The top bar of every page. A missed ring takes a place of the screen's own number of them (its hello, twelve on
        most boards), not of the six any screen has."""
        manager, most = self.manager, self.manager.ceilings(self.inbox)[2]
        # Each entity's item names the tile whose card it opens, to a screen that takes cards from its top bar.
        cards = bar_cards(self.tiles) if BAR_CARDS_FEATURE in self.features else None
        return [self.before['bars'][i] if self.bar_unchanged(i) else
                with_missed(manager.header_message({'header': {'items': bar_items(page)}}, self.features, cards)['items'], self.missed, most)
                for i, page in enumerate(self.pages)]

    def bar_unchanged(self, i):
        shows = self.dependencies[i]
        return not self.full and self.before.get('missed') == self.missed and (
            self.dirty.isdisjoint(shows) or self.manager.paced((self.inbox, 'bar', i), shows, self.dirty))

    # ----- The delivery

    def current(self):
        saved = self.manager.store.get(self.inbox)
        return saved is not None and saved.get('revision') == self.revision

    async def deliver(self, values, bars):
        manager, inbox, sender, before = self.manager, self.inbox, self.sender, self.sender.confirmed
        region, sections = manager.page_region(inbox), sections_drawn(self.features)
        # An alarm's tiles are drawn at the moment they go (page_delivery.Sender.synchronize): the rest of this round may
        # have waited seconds for a forecast or a calendar. They are kept until the next round (page_values), so they hold
        # the manager and never this Round: it holds the one before it, and no round was ever freed (GitHub #619).
        urgent = {i: (tile, functools.partial(manager.tile_message, i, tile, lamps=self.lamps, features=self.features, inbox=inbox))
                  for i, tile in enumerate(self.tiles) if tile['entity'].startswith('alarm_control_panel.')}
        wanted = page_delivery.configuration(self.record, region, self.bar, sections, self.marks)
        # A layout this screen already refused is refused again without a word to it (Sender.failed_revision): the status
        # keeps the reason, instead of saying Applying on every pass and pushing the editor each time.
        if before != wanted and sender.failed_revision != wanted:
            manager.status[inbox] = 'Applying'
            manager.notify()
        try:
            rev = await sender.synchronize(inbox, self.record, region, values, bars, self.current, self.bar,
                                           section_sums(manager, self.record['layout']) if sections else None, self.marks, urgent)
        except page_delivery.Superseded:
            manager.ha.changed.set()
            return True
        except page_delivery.Refused as error:
            manager.status[inbox] = error.message
            return False
        if not self.current():
            manager.ha.changed.set()
            return True
        manager.sent[inbox] = {'protocol': 2, 'rev': rev, 'saved_revision': self.revision}
        manager.page_values[inbox] = {**self.key(), 'dependencies': self.dependencies, 'values': values, 'bars': bars,
                                      'missed': self.missed, 'rev': rev, 'urgent': urgent}
        # The hello of this delivery told us the screen takes lamps, or anything else new: the next round sends them.
        if self.taken() != (self.lamps, self.features):
            manager.ha.changed.set()
        manager.status[inbox] = 'Applied'
        manager.last[inbox] = time.monotonic()
        if before != rev: manager.pinged[inbox] = manager.last[inbox]
        return before != rev
