"""What every tool works with (docs/MCP.md): the screens by the names people use, the entities of the home, and one way to change a
layout. That way is the editor's: its checks (Manager.check_supported), its save with the revision it read
(Manager.save_pages), so a change made in the editor meanwhile is never overwritten; and a copy of the layout is kept first."""
import asyncio
import logging
import re

import core
import home_facts
from i18n import t
from layout_migrations import migrate_legacy
from layout_store import CommitUncertain, Conflict
from mcp_server.draft import Draft
from mcp_server.history import History
from mcp_server.presses import check_action
from mcp_server.seats import Glass
from mcp_server.tool import Refused, line, unknown
from mcp_server.within import DEEP, run_by, scripts_in, steps_of
from page_layout import FORMAT, fingerprint, grid_of_record, sections_of

LOG = logging.getLogger('screen_manager')
# How often a change starts again when the layout was saved by someone else while it was checked.
ROUNDS = 3
# Attributes that let whoever reads them fetch a camera's picture.
SECRET = re.compile(r'access_token|entity_picture', re.I)


class Home:
    def __init__(self, manager, folder):
        self.manager, self.ha = manager, manager.ha
        self.history = History(folder / 'mcp-history.json')
        # One change at a time: an assistant that calls two tools at once has them done one after the other.
        self.turn = asyncio.Lock()
        # The first layout of a screen that has none saved: the same one every time it is read, so its page keeps its id.
        self.starters = {}

    # ----- The screens

    def screens(self):
        return self.manager.screens()

    def inbox(self, screen):
        return self.manager.aliases.get(screen['id'], screen['id'])

    def name(self, screen):
        return self.manager.labels.get(screen.get('device_id')) or screen['name']

    def screen(self, wanted=None):
        """The one screen a word means: its name in Tessera or in Home Assistant, its device name, its room or its title."""
        screens = self.screens()
        if not screens:
            raise Refused('No screen is connected to Tessera yet. A new screen is added in the Tessera app itself.')
        key = core.loose(wanted)
        found = [screen for screen in screens if key and key in (core.loose(self.name(screen)), core.loose(screen['id']))]
        screen = found[0] if len(found) == 1 else core.match_screen(screens, wanted, self.manager.layouts)
        return self.manager.with_its_board(screen)

    def grid(self, screen):
        return self.manager.layout_grid(self.inbox(screen), screen)

    def record(self, screen):
        """A screen's saved layout, or the first one of a screen that has none yet, with the revision to save it over."""
        inbox = self.inbox(screen)
        record = self.manager.store.get(inbox)
        if record is None:
            grid = self.grid(screen)
            key = (inbox, grid.columns, grid.rows)
            if key not in self.starters:
                self.starters[key] = migrate_legacy({'title': self.name(screen), 'tiles': []}, grid)
            return {**self.starters[key], 'revision': None, 'sourceGrid': {'columns': grid.columns, 'rows': grid.rows}}
        if record['format'] != FORMAT:
            raise Refused(t('addon.errors.pages.migration_pending'))
        return record

    def draft(self, screen, record=None):
        record, grid = record or self.record(screen), self.grid(screen)
        if grid != grid_of_record(record):
            raise Refused(t('addon.errors.pages.adaptation'))
        return Draft(record['layout'], grid, self.ha, self.glass(screen))

    def glass(self, screen):
        """What this screen's glass has room for: a console, a sidebar."""
        values = self.manager.settings_view(screen)['values']

        def plugin(entity):
            name, tile = core.plugin_tile(entity) or (None, None)
            entry = name and self.manager.plugins.known(name, self.inbox(screen))
            return next((one for one in entry.manifest['tiles'] if one['id'] == tile), None) if entry else None
        return Glass(core.shape_of(screen), values.get('page_buttons') is not False, self.sections(screen), plugin)

    def sections(self, screen):
        return core.has_module(screen, 'sections')

    # ----- A change

    async def change(self, wanted, what, edit, undoes=(), trusted=False):
        """One change of a screen's layout. `edit(draft)` makes it and may refuse; its answer comes back beside the draft:
        (screen, draft, answer, the id to take it back with, or None when nothing changed). `trusted`: the layout was on
        this screen before (undo), so an action Home Assistant no longer has does not stand in its way."""
        what = line(what, 120)
        self.ha.scripts = {}   # read anew: somebody may have changed one since
        async with self.turn:
            screen = self.screen(wanted)
            for _ in range(ROUNDS):
                record = self.record(screen)
                draft = self.draft(screen, record)
                answer = edit(draft)
                if await self.learn(draft.layout):
                    draft = self.draft(screen, record)   # once more, now that is known what its scripts do
                    answer = edit(draft)
                document = draft.document(self.sections(screen))
                if in_order(document) == in_order(record['layout']):
                    return screen, draft, answer, None
                if not trusted:
                    self.check(record['layout'], document)
                await self.manager.check_supported(self.inbox(screen), {'format': FORMAT, 'layout': document})
                try:
                    change = self.save(screen, record, document, what, undoes)
                    self.left_behind(draft, record['layout'])
                    return screen, draft, answer, change
                except Conflict:
                    continue   # saved by someone else while Home Assistant was asked: from what is there now
            raise Refused('The layout of this screen is being changed by someone else right now. Read the screen again and try once more.')

    def save(self, screen, record, document, what, undoes=()):
        """Keep the layout there is, then save the new one. No copy, no save."""
        inbox = self.inbox(screen)
        try:
            change = self.history.keep(inbox, record['layout'], record['sourceGrid'], what, undoes)
        except OSError as error:
            LOG.warning('MCP: no copy of the layout could be kept (%s), so nothing was changed', type(error).__name__)
            raise Refused('Tessera could not keep a copy of the layout to go back to (its storage is full or cannot be written), so nothing was changed.') from None
        try:
            saved = self.manager.save_pages(inbox, {'format': FORMAT, 'layout': document, 'revision': record['revision']})
        except CommitUncertain:
            # It stands on the disk, though perhaps not for good: the copy from before stays, or there would be no way back.
            LOG.warning('MCP: %s: the layout was written, but the disk did not confirm it', self.name(screen))
            raise Refused('The change was written, but the storage did not confirm it. Read the screen to see what is there; undo takes it back.') from None
        except BaseException:
            self.mark(self.history.drop, inbox, change)
            raise
        self.mark(self.history.done, inbox, change, saved['layout'])
        LOG.info('MCP: %s: %s', self.name(screen), what)
        return change

    @staticmethod
    def mark(write, *given):
        """A mark on a copy after the save. The save is what counts: when the mark cannot be written, only that is lost."""
        try:
            write(*given)
        except OSError as error:
            LOG.warning('MCP: the list of changes could not be brought up to date (%s)', type(error).__name__)

    @staticmethod
    def touched_by_hand(entries, layout):
        """Whether somebody changed the screen after one of these changes, the newest first: each left a layout, and the next one,
        or the screen of now, should have started from just that."""
        return any(entry.get('after') != fingerprint(later) for entry, later in zip(entries, [layout, *(entry['layout'] for entry in entries)]))

    def check(self, before, after):
        """The entities and the actions a change puts on the glass: each one Home Assistant has. The app's save says that one is
        gone, not which. One that was there already is left alone."""
        for entity in entities(after) - entities(before):
            self.entity(entity)
        if shown_secrets(after) - shown_secrets(before):
            raise Refused('An access token or the address of a picture that holds one does not go on the glass.')
        known = list(presses(before))
        for press in presses(after):
            if press not in known:
                check_action(self.ha, press['action'], press.get('data'), press.get('target'), 'The action of a button')

    async def learn(self, value):
        """Read what is inside the scripts a layout or a press names, and those they start themselves. Whether there was one to read."""
        asked, found = set(), scripts_in(value)
        for _ in range(DEEP):
            wanted = found - asked - set(self.ha.scripts)
            if not wanted:
                break
            await self.ha.learn_scripts(wanted)
            asked |= wanted
            found = {inner for script in wanted for action, targets, _ in steps_of(self.ha.scripts.get(script))
                     for target in targets or [None] if (inner := run_by(action, target))}
        return bool(asked)

    def left_behind(self, draft, before):
        """A script Tessera made whose last button just went: it is still in Home Assistant."""
        for script in sorted(scripts_in(before) - scripts_in(draft.layout)):
            if script.startswith('script.tessera_') and script in self.ha.states and not self.places_of(script):
                draft.note(f'{script} is on no screen any more, and is still in Home Assistant. Ask the person whether it may go too (remove_made).')

    def places_of(self, script):
        """Where a script is on the screens now: ["page 2 of Hall"]."""
        found = []
        for screen in self.screens():
            record = self.manager.store.get(self.inbox(screen)) or {}
            for n, page in enumerate((record.get('layout') or {}).get('pages') or ()):
                if script in scripts_in(page):
                    found.append(f'page {n + 1} of {self.name(screen)}')
        return found

    async def publish(self):
        """The layout sensors in Home Assistant follow, without holding up an answer for long."""
        try:
            await asyncio.wait_for(self.manager.publish_layouts(), 5)
        except TimeoutError:
            LOG.info('MCP: the layout sensors follow later')

    def on_glass(self, screen):
        """What becomes of a change: whether the screen is there to take it."""
        return 'The screen shows it in a moment.' if screen.get('online') else 'The screen is offline; it shows this when it is back.'

    # ----- The home

    def facts(self):
        ha = self.ha
        return home_facts.facts(ha.registry, ha.states, ha.devices, ha.areas, getattr(ha, 'floors', []),
                                {screen.get('device_id') for screen in self.screens() if screen.get('device_id')})

    def entity(self, entity):
        """An entity's id as Home Assistant has it, or Refused with the nearest."""
        entity = str(entity or '').strip().lower()
        if entity in self.ha.states:
            return entity
        domain = entity.split('.')[0]
        raise unknown('entity', entity, [one for one in self.ha.states if one.split('.')[0] == domain] if '.' in entity else [],
                      '' if '.' in entity else '; an entity is written as domain.name (find_entities finds it)')


def in_order(layout):
    """A layout in one way of writing it, to compare two: the tiles and sections of a page by their cells, for in which order
    the document lists them says nothing, and a clock with the face it has when none is named."""
    by_cell = lambda one: (one['placement']['row'], one['placement']['column'])

    def said(tile):
        clock = tile['content'] == {'kind': 'builtin', 'name': 'clock'}
        return {**tile, 'appearance': {'display': core.DISPLAYS['screen'][0], **tile['appearance']}} if clock else tile
    return {**layout, 'pages': [{**page, 'tiles': sorted(map(said, page['tiles']), key=by_cell), **({'sections': sorted(page['sections'], key=by_cell)} if page.get('sections') else {})}
                                for page in layout['pages']]}


def entities(layout):
    """Every entity of a layout that is shown somewhere: its tiles, the keys under a clock, the top bars and the sections."""
    return {entity for page in layout['pages'] for entity in (
        *(one['content'].get('entityId') for tile in page['tiles'] for one in (tile, *tile.get('children', ()))),
        *(item.get('entity') for item in page['topbar']['trailing']), *(section.get('summary') for section in sections_of(page))) if entity}


def shown_secrets(layout):
    """The second lines and templates of a layout that would show the key of a camera or a picture as text."""
    return {str(text) for page in layout['pages'] for tile in page['tiles'] for part in ('appearance', 'interaction', 'content')
            for text in texts(tile.get(part)) if SECRET.search(text)}


def texts(value):
    if isinstance(value, str):
        return [value]
    return [text for one in (value.values() if isinstance(value, dict) else value if isinstance(value, list) else ()) for text in texts(one)]


def presses(layout):
    """Every press of a layout that performs an action."""
    return [press for page in layout['pages'] for tile in page['tiles']
            for press in (tile['interaction'].get('button') or {}).values() if isinstance(press, dict) and 'action' in press]
