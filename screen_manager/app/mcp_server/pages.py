"""The tools for pages, sections, the top bar and a whole screen, and the one that takes a change back (docs/MCP.md)."""
from copy import deepcopy

import core
from core.grid import Grid
from mcp_server import form, looks
from mcp_server.draft import PAGE_FIELDS
from mcp_server.home import in_order
from mcp_server.seats import place_of
from mcp_server.tiles import PAGE, PAGE_TILE, REF, Writer, count
from mcp_server.tool import SCREEN, Refused, Tool, brief, flag, number, several, text, thing
from page_layout import sections_of, tiles_in

SECTION = {
    'title': text('The title of the block.'), 'icon': text('An icon by its name.'), 'summary': text('An entity whose state stands beside the title.'),
    'contrast': flag('true: a darker block, that stands out.'), 'contrast_tiles': flag('true: with contrast, darker tiles too.'),
    'place': text('Instead of a titled block: console (a band at the top with a large ring to turn per thing) or sidebar (a column at the left with the clock, the weather, an agenda). Their place and size are the screen\'s.'),
    'light': flag('Only for the console: true for a light one.'),
    'row': number('The row of its top left cell, from 1. Left out: where it fits.', 1), 'column': number('The column of its top left cell, from 1.', 1),
    'columns': number('How many columns wide. Left out: as its tiles need.', 1), 'rows': number('How many rows high.', 1)}
BAR = 'clock, date, wifi, battery, link, or an entity id; or an object: {"type": "entity", "entity": "sensor.x", "content": "state" or "icon", "icon": "auto", "show": "always"}'
LOOK = {
    'title': text('The title in the top bar. Empty: the title of the screen.'), 'icon': text('The icon of the page in the dock. auto: one that fits its title and its tiles.'),
    'in_swipe': flag('false: swiping skips the page; only a tile or the dock goes to it.'), 'in_dock': flag('false: the page is not in the dock.'),
    'home_key': flag('false: without the key to the first page.'), 'top_bar': several(f'What stands at the right of the top bar, in order: {BAR}.', {})}
CONTENT = {
    'tiles': several('The tiles outside the sections, in their order. Without a row and column each takes the next free place.', PAGE_TILE),
    'sections': several('Titled blocks with their tiles, with every setting set_section takes.', thing('', (), title=SECTION['title'], place=SECTION['place'], icon=SECTION['icon'],
                                                                                                        tiles=several('The tiles in this section, as in `tiles`.', thing('', ('entity',), entity=text('As in add_tiles.')))))}
CONFIRM = flag('true: yes, also take away what is there. Ask the person first.')
FORM = 'The form is that of read_screen, so what that shows can be changed and written back.'
SAME = 'The arguments of a page are those of add_page.'


class Pages(Writer):
    def tools(self):
        screen, page = {'screen': SCREEN}, {'page': PAGE}
        return [
            Tool('add_page', 'Add a page', f'Add a page with its tiles and sections in one go. {FORM} Read the guide on design first.', self.add,
                 {**screen, **LOOK, **CONTENT, 'position': number('Its place among the pages, from 1. Left out: last.', 1), 'home': flag('true: it becomes the home page.')}),
            Tool('update_page', 'Change a page', 'Change the title, icon, top bar, order or role of a page. Its tiles stay as they are.', self.update,
                 {**screen, **page, **LOOK, 'position': number('Its new place among the pages, from 1.', 1), 'home': flag('true: this is the home page.')}, ('page',), again=True),
            Tool('replace_page', 'Lay out a page anew', f'Put other tiles and sections on a page in place of what it has. {FORM} {SAME} A tile that keeps its id stays the same tile. '
                 'Refused without `confirm` when tiles would be lost.', self.replace, {**screen, **page, **brief({**LOOK, **CONTENT}), 'confirm': CONFIRM}, ('page',), destroys=True, again=True),
            Tool('remove_page', 'Remove a page', 'Take a page off the screen, with its tiles and the tiles that only go to it. Refused without `confirm` when it has tiles.',
                 self.remove, {**screen, **page, 'confirm': CONFIRM}, ('page',), destroys=True),
            Tool('arrange_page', 'Tidy a page', 'Close the gaps on a page, put its tiles in another order, or group them in sections by room or by kind.', self.arrange,
                 {**screen, **page, 'order': several('The tiles that come first, in this order; the others follow.', text(REF)),
                  'group_by': text('room or kind: a section per room or per kind of entity. none: no sections. Left out: the sections stay.', ['room', 'kind', 'none'])}, ('page',), again=True),
            Tool('set_section', 'Add or change a section', 'Add a titled block to a page around tiles that are there, or change one: its title, icon, look, place or size. '
                 'Tiles in `tiles` come into it.', self.section,
                 {**screen, 'page': text('The page. May be left out for a section that is there.'), 'section': text('The section to change, by its title or id. Left out: a new one.'),
                  **SECTION, 'tiles': several('Tiles of this page that go in it.', text(REF))}),
            Tool('remove_section', 'Remove a section', 'Take a titled block away. Its tiles stay on their places, or go too with `tiles_too`.', self.unsection,
                 {**screen, 'page': text('The page it is on.'), 'section': text('The section, by its title or id.'), 'tiles_too': flag('true: its tiles go as well.')}, ('section',), destroys=True),
            Tool('set_top_bar', 'Set the top bar', 'What stands at the right of the top bar, on one page or on all of them, and the title of the screen, which a page without one shows.',
                 self.bar, {**screen, 'page': text('Only this page. Left out: every page.'), 'items': LOOK['top_bar'], 'screen_title': text('The title of the screen.')}, again=True),
            Tool('copy_page', 'Copy a page', 'Copy a page with its tiles, on the same screen or to another one. On a screen with another grid the tiles find new places, on more pages when '
                 'they need them.', self.copy, {**screen, **page, 'to_screen': text('The screen it goes to. Left out: the same one.'), 'title': text('The title of the copy.')}, ('page',)),
            Tool('write_screen', 'Lay out a whole screen', f'Every page of a screen at once, in place of what it has. {FORM} {SAME} A page or tile that keeps its id stays the same one. '
                 'Refused without `confirm` when tiles would be lost.', self.whole,
                 {**screen, 'title': text('The title of the screen.'), 'pages': several('The pages, in their order.', thing('', (), **brief({**LOOK, **CONTENT}), id=text('The id of a page that is there.'),
                                                                                                                          home=flag('true: the home page. Left out: the first.'))),
                  'confirm': CONFIRM}, ('pages',), destroys=True, again=True),
            Tool('undo', 'Take a change back', 'Put a screen back as it was before a change made here: the last one, or the one named by `change` with everything after it. '
                 'An undo can be undone too, by its own id. It is about pages and tiles: change_settings, set_screensaver and rename_screen answer what was there `before`, to put back with the same tool.', self.undo,
                 {**screen, 'change': text('The id of the change (list_changes). Left out: the last one.'), 'confirm': flag('true: also when somebody changed the screen in Tessera since, or a button comes back that opens something at one touch.')}, destroys=True),
        ]

    # ----- One page

    async def add(self, screen=None, position=None, home=None, tiles=(), sections=(), **look):
        tiles, sections, all_tiles = own(tiles, sections)

        def edit(draft):
            page = draft.add_page(look, position)
            if home:
                draft.layout['homePageId'] = page['id']
            draft.fill(page, tiles, sections)
            return draft.for_the_empty([page])
        await looks.dress(self.home, screen, all_tiles, edit)
        return await self.write(screen, f'Added page "{look.get("title") or "without a title"}"', edit, lambda draft, pages: f'Added page {draft.pages.index(pages[0]) + 1}.')

    async def update(self, page, screen=None, position=None, home=None, **look):
        if not look and position is None and home is None:
            raise Refused('Say what changes on the page.')

        def edit(draft):
            found = draft.page(page)
            draft.page_look(found, look)
            if position is not None:
                draft.move_page(found, position)
            if home:
                draft.layout['homePageId'] = found['id']
            elif home is False and draft.layout['homePageId'] == found['id']:
                raise Refused('A screen always has a home page: make another page that instead.')
            return [found]
        return await self.write(screen, f'Changed page {page}', edit, 'Changed the page.')

    async def replace(self, page, screen=None, tiles=None, sections=None, confirm=False, **look):
        if tiles is None and sections is None:
            raise Refused('Give the tiles or sections of the page; update_page changes only its title and look.')
        tiles, sections, all_tiles = own(tiles, sections)

        def edit(draft):
            found = draft.page(page)
            lost(draft, found['tiles'], all_tiles, confirm, 'replace_page')
            draft.page_look(found, look)
            draft.fill(found, tiles, sections, ids_of([found]))
            return [found]
        await looks.dress(self.home, screen, all_tiles, edit)
        return await self.write(screen, f'Laid out page {page} anew', edit, 'Laid out the page.')

    async def remove(self, page, screen=None, confirm=False):
        def edit(draft):
            found = draft.page(page)
            lost(draft, found['tiles'], (), confirm, 'remove_page')
            draft.remove_page(found)
            return []
        return await self.write(screen, f'Removed page {page}', edit, 'Removed the page.')

    async def arrange(self, page, screen=None, order=(), group_by=None):
        facts = self.home.facts() if group_by in ('room', 'kind') else None

        def edit(draft):
            found = draft.page(page)
            if group_by == 'none':
                found['sections'] = [section for section in sections_of(found) if 'place' in section]
            draft.arrange(found, order)
            if facts:
                draft.group(found, self.labels(draft, facts, group_by))
            draft.touched += found['tiles']
            return [found]
        return await self.write(screen, f'Tidied page {page}', edit, 'Tidied the page.')

    def labels(self, draft, facts, by):
        """What names the section of a tile: (title, icon), or None for one that belongs in none."""
        areas = {area['id']: area for area in facts['areas']}
        rows = {fact['id']: fact for fact in facts['entities']}

        def label(tile):
            entity = tile['content'].get('entityId')
            if not entity:
                return None
            if by == 'kind':
                return KINDS.get(entity.split('.')[0], ('Other', None))
            area = areas.get((rows.get(entity) or {}).get('area'))
            return (core.short(area['name'], 40), None) if area else None
        return label

    # ----- Sections and the top bar

    async def section(self, screen=None, page=None, section=None, **data):
        def edit(draft):
            there, found = (draft.page(page) if page else None), None
            if section is not None:
                there, found = draft.section(section, there)
            elif there is None:
                raise Refused('Name the page the new section goes on.')
            made = draft.set_section(there, found, data)
            draft.touched += tiles_in(there, made)
            return [there]
        return await self.write(screen, f'Changed section {section}' if section else f'Added section {data.get("title") or data.get("place")}', edit, 'Set the section.')

    async def unsection(self, section, screen=None, page=None, tiles_too=False):
        def edit(draft):
            there, found = draft.section(section, draft.page(page) if page else None)
            draft.remove_section(there, found, tiles_too)
            return [there]
        return await self.write(screen, f'Removed section {section}', edit, 'Removed the section.')

    async def bar(self, screen=None, page=None, items=None, screen_title=None):
        if items is None and screen_title is None:
            raise Refused('Give the items, a screen_title, or both.')

        def edit(draft):
            pages = [draft.page(page)] if page else list(draft.pages)
            if items is not None:
                for one in pages:
                    draft.page_look(one, {'top_bar': items})
            if screen_title is not None:
                draft.layout['title'] = screen_title.strip()
            return pages
        return await self.write(screen, 'Changed the top bar', edit, 'Set the top bar.')

    # ----- Between screens, and a whole one

    async def copy(self, page, screen=None, to_screen=None, title=None):
        source = self.home.screen(screen)
        origin, tiles = await self.home.knowing(lambda known: ((origin := self.home.draft(source, None, known)), dict(origin.tiles())))
        found = origin.page(page)
        shown = form.page_out(origin.layout, found, tiles[found['id']])
        same = to_screen is None or self.home.screen(to_screen)['id'] == source['id']
        target = source if same else self.home.screen(to_screen)
        look = {key: value for key, value in shown.items() if key in PAGE_FIELDS} | ({'title': title} if title is not None else {})

        def edit(draft):
            if same:
                made = draft.add_page(look, draft.pages.index(draft.page(found['id'])) + 2)
                draft.fill(made, shown['tiles'], shown['sections'])
                return [made]
            tiles, blocks = carried(draft, shown['tiles'], shown['sections'], (origin.grid.columns, origin.grid.rows))
            tiles = [tile for tile in (portable(draft, tile, draft.grid) for tile in tiles) if tile]
            if (draft.grid.columns, draft.grid.rows) == (origin.grid.columns, origin.grid.rows) and len(blocks) == len(shown['sections']):
                made = draft.add_page(look)
                draft.fill(made, tiles, blocks)
                return draft.for_the_empty([made])
            return draft.for_the_empty(self.spread(draft, look, tiles, blocks))
        name = form.title_of(found) or str(shown['number'])
        return await self.write(self.home.name(target) if not same else screen, f'Copied page {name}', edit,
                                lambda draft, pages: f'Copied the page{f", on {len(pages)} pages" if len(pages) > 1 else ""}.')

    def spread(self, draft, look, tiles, sections):
        """The tiles of a page on a screen with another grid: with their sections when these fit one page, else one after the
        other, on as many pages as they need."""
        free = [{key: value for key, value in tile.items() if key not in ('row', 'column')} for tile in tiles]
        blocks = [{key: section[key] for key in ('id', 'place', 'light', 'title', 'icon', 'summary', 'contrast', 'contrast_tiles') if key in section} for section in sections]
        page = draft.add_page(look)
        try:
            draft.fill(page, free, blocks)
            return [page]
        except Refused:
            if blocks:
                draft.note('The sections did not fit this screen; the tiles stand without them.')
        draft.touched.clear()
        page['tiles'] = []
        page.pop('sections', None)
        pages = [page]
        for tile in free:
            if draft.glass.only_there(tile['entity']):
                draft.note(f'{tile["entity"]} lives in a sidebar alone, so it did not come along.')
                continue
            for one in pages:
                try:
                    draft.put(one, tile)
                    break
                except Refused:
                    if not one['tiles']:
                        raise   # it does not even fit an empty page
            else:
                pages.append(draft.add_page(look))
                draft.put(pages[-1], tile)
        return pages

    async def whole(self, pages, screen=None, title=None, confirm=False):
        if not pages:
            raise Refused('A screen has at least one page.')
        parts = [own(page.get('tiles'), page.get('sections')) for page in pages]
        pages = [{**page, 'tiles': tiles, 'sections': sections} for page, (tiles, sections, _) in zip(pages, parts)]
        all_tiles = [tile for *_, mine in parts for tile in mine]

        def edit(draft):
            if len(pages) > draft.grid.pages:
                raise Refused(f'This screen holds {draft.grid.pages} pages.')
            before, ids = {page['id']: page for page in draft.pages}, ids_of(draft.pages)
            lost(draft, [tile for page in draft.pages for tile in page['tiles']], all_tiles, confirm, 'write_screen')
            draft.layout['pages'] = []
            # Every page first, so a tile of one may go to another by its title.
            made = []
            for data in pages:
                old = before.pop(data.get('id'), None)
                if old:
                    page = {**deepcopy(old), 'tiles': []}
                    page.pop('sections', None)
                    draft.pages.append(page)
                    draft.page_look(page, data)
                else:
                    page = draft.add_page(data)
                made.append((page, data))
            home = next((page for page, data in made if data.get('home')), None)
            draft.layout['homePageId'] = home['id'] if home else draft.layout['homePageId'] if draft.layout['homePageId'] in draft.ids() else draft.pages[0]['id']
            if title is not None:
                draft.layout['title'] = title.strip()
            for page, data in made:
                draft.fill(page, data.get('tiles') or (), data.get('sections') or (), ids)
            return [page for page, _ in made]
        await looks.dress(self.home, screen, all_tiles, edit)
        return await self.write(screen, f'Laid out the whole screen, {len(pages)} page{"" if len(pages) == 1 else "s"}', edit, 'Laid out the screen.')

    # ----- Back

    async def undo(self, screen=None, change=None, confirm=False):
        found = self.home.screen(screen)
        inbox, taken, counted = self.home.inbox(found), [], []

        def edit(draft):
            # A change somebody took back by hand has nothing left to take back: the one before it is meant.
            entries, gone, now = self.home.history.of(inbox), self.home.history.undone(inbox), in_order(draft.layout)
            at = next((n for n, entry in enumerate(entries) if (entry['id'] == change if change else
                                                                 entry['id'] not in gone and 'undoes' not in entry and in_order(entry['layout']) != now)), None)
            if at is None:
                raise Refused(f'There is no change "{change}" of this screen (list_changes shows them).' if change else 'There is no change left to take back.')
            entry = entries[at]
            if change and change in gone:
                raise Refused('This change was taken back already.')
            if entry['grid'] != {'columns': draft.grid.columns, 'rows': draft.grid.rows}:
                raise Refused('The screen had another grid then, so its layout of that time does not fit it now.')
            by_hand = self.home.touched_by_hand(entries[:at + 1], draft.layout)
            taken[:] = [one['id'] for one in entries[:at + 1]]
            counted[:] = [one for one in entries[:at + 1] if one is entry or (one['id'] not in gone and 'undoes' not in one)]
            draft.layout = deepcopy(entry['layout'])
            why = [*(['Somebody changed this screen in Tessera after that, and taking it back undoes that work too.'] if by_hand else ()),
                   *([f'It brings back {", ".join(opening)}, which now opens something at one touch, without a question: its script does something else than it did, or was put there like that.']
                     if (opening := draft.reopened()) else ())]
            if why and not confirm:
                raise Refused(' '.join(why) + ' Ask the person, then use confirm: true.')
            return draft.pages
        return await self.write(self.home.name(found), 'Took a change back', edit, lambda draft, pages: f'Took back {len(counted)} change{"" if len(counted) == 1 else "s"}.',
                                taken, trusted=True)


KINDS = {**{kind: ('Lights', 'lightbulb-group') for kind in ('light',)}, 'switch': ('Switches', None), 'input_boolean': ('Switches', None),
         'climate': ('Climate', 'thermostat'), 'humidifier': ('Climate', 'thermostat'), 'water_heater': ('Climate', 'thermostat'), 'fan': ('Climate', 'thermostat'),
         'cover': ('Covers', None), 'media_player': ('Media', None), 'sensor': ('Sensors', None), 'binary_sensor': ('Sensors', None), 'weather': ('Weather', None),
         'camera': ('Cameras', None), 'image': ('Cameras', None), 'scene': ('Scenes', None), 'script': ('Scenes', None), 'automation': ('Scenes', None),
         'button': ('Scenes', None), 'input_button': ('Scenes', None), 'lock': ('Security', None), 'alarm_control_panel': ('Security', None), 'person': ('People', None),
         'calendar': ('Plans', None), 'todo': ('Plans', None), 'vacuum': ('Cleaning', None)}


def own(tiles, sections):
    """The tiles and sections of a page as objects of their own, and all their tiles together."""
    tiles = looks.own(tiles)
    sections = [{**section, 'tiles': looks.own(section.get('tiles'))} if isinstance(section, dict) else section for section in sections or ()]
    return tiles, sections, [*tiles, *(tile for section in sections if isinstance(section, dict) for tile in section['tiles'])]


def ids_of(pages):
    return {one['id'] for page in pages for one in [*page['tiles'], *sections_of(page)]}


def lost(draft, before, given, confirm, tool):
    """Refused when a rewrite would drop tiles and nobody said it may. A tile stays when it is given again, by its id or
    by its entity."""
    ids = {tile.get('id') for tile in given if isinstance(tile, dict)}
    entities = [str(tile.get('entity') if isinstance(tile, dict) else tile).strip() for tile in given]
    gone = []
    for tile in before:
        entity = draft.entity_of(tile)
        if tile['id'] in ids:
            continue
        if entity in entities:
            entities.remove(entity)
            continue
        gone.append(tile['appearance']['label'] or entity)
    if gone and not confirm:
        raise Refused(f'This would take {count(gone)} away: {", ".join(gone[:20])}{", ..." if len(gone) > 20 else ""}. '
                      f'Ask the person whether that is right, then call {tool} again with confirm: true. (undo brings them back as well.)')


def carried(draft, tiles, sections, grid):
    """A page's tiles and sections for another screen: without a console or a sidebar that screen has no room for, and the tiles
    of one without the size it gave them."""
    kept = [section for section in sections if (draft.has_room(place_of(section['place'])) if 'place' in section else draft.glass.draws)]
    places, stay = ({section['place'] for section in some if 'place' in section} for some in (sections, kept))
    if places - stay:
        draft.note(f'That screen has no room for the {" and the ".join(sorted(places - stay))}, so its tiles stand among the others.')
    out = []
    for tile in tiles:
        home = tile.get('section') if tile.get('section') in places else None
        if home and (home not in stay or grid != (draft.grid.columns, draft.grid.rows)):
            tile = {key: value for key, value in tile.items() if key not in ('row', 'column', 'size', *(() if home in stay else ('section',)))}
        out.append(tile)
    return out, kept


def portable(draft, tile, grid: Grid):
    """A tile as another screen can take it: in a size that screen has, without ways to pages it does not have."""
    entity = tile['entity']
    if entity.startswith(form.PAGE) and entity != form.PAGE + 'home':
        draft.note('A tile that goes to a page of the other screen was left out.')
        return None
    out = {key: value for key, value in tile.items() if key != 'id'}
    if out.get('size', 'single') not in core.sizes_of(grid):
        wide, high = core.Grid(max(grid.columns, 8), max(grid.rows, 8)).dimensions(out['size']) if out.get('size') != 'full' else (2, 2)
        out['size'] = 'square' if wide >= 2 and high >= 2 and 'square' in core.sizes_of(grid) else 'wide' if wide >= 2 and 'wide' in core.sizes_of(grid) else 'single'
        draft.note(f'{entity} became {out["size"]}: this screen has no {tile["size"]}.')
    button = {name: dict(press) if isinstance(press, dict) else press for name, press in (out.get('button') or {}).items()}
    for name in ('tap', 'hold'):
        if isinstance(button.get(name), dict) and button[name].pop('page', None) is not None:
            draft.note(f'{tile.get("name") or entity} no longer goes to a page of the other screen.')
            if not button[name]:
                button.pop(name)
    if entity == 'screen.button' and 'tap' not in button:
        return None
    if 'button' in out:
        out.pop('button')
        if button.get('tap') or button.get('hold'):
            out['button'] = button
    return out
