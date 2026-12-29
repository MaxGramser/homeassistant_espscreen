"""The tools for tiles, and what every tool that changes a layout says afterwards (docs/MCP.md)."""
from mcp_server import form, looks, options
from mcp_server.ideas import ideas
from mcp_server.tool import SCREEN, ANY, Answer, Refused, Tool, number, several, text, thing

PAGE = text('The page: its id (best), title or number from 1.')
PRESS = 'A key on the glass acts for whoever presses it: before you put a lock, a door, a gate, an alarm or a valve on one, be sure it was asked for. Such a tap asks "are you sure" first, unless you give "ask": false.'
TILE = {
    'entity': text('An entity id (find_entities), one of the screen\'s own such as screen.clock, screen.button or screen.text (guide topic "tiles"), "page:<page>" to go to a page, '
                   'or "plugin:<plugin>.<tile>" (list_plugins).'),
    'name': text('The name on the tile; left out, Home Assistant\'s own.'),
    'size': text(options.ANY_TILE['size'] + '. ' + looks.LEFT_OUT), 'row': number('The row of its top left cell, from 1. Left out: the first free place.', 1),
    'column': number('The column of its top left cell, from 1.', 1), 'icon': text(options.ANY_TILE['icon']), 'display': text('How it draws itself; describe_entity says which.'),
    'controls': text('What can be operated on the tile; describe_entity says which.'), 'color': text(options.ANY_TILE['background']),
    'line': text('Words of one\'s own on the second line.'), 'tap': text(options.ANY_TILE['tap']), 'button': thing(options.ANY_TILE['button']),
}
TILE_WORDS = 'A tile takes more options than these: describe_entity lists all of them for an entity, and they go beside the others here.'
NEW_TILE = thing(TILE_WORDS, ('entity',), **TILE)
# The same tile inside a page: the schema is short there, for an assistant carries every schema along in every conversation.
PAGE_TILE = thing('A tile, as in add_tiles, with every option that takes.', ('entity',), entity=text('As in add_tiles.'), name=text('Its name.'), size=text('single, wide, tall, square, full, or 3x2. ' + looks.LEFT_OUT),
                  row=number('From 1; left out, the first free place.', 1), column=number('From 1.', 1), display=text('As in add_tiles.'), controls=text('As in add_tiles.'),
                  button=thing('What a press does, as in add_tiles; a tile that is only a button is the entity screen.button: {"tap": {"action": "scene.turn_on", "target": "scene.<name>"}}.'))
REF = 'The tile: its id (read_screen), or its entity or name when there is one of it.'


class Writer:
    """What the tools that change a layout share."""

    def __init__(self, home):
        self.home, self.manager, self.ha = home, home.manager, home.ha

    async def write(self, screen, what, edit, said, undoes=(), trusted=False):
        """Make a change and tell of it. `edit(draft)` gives the pages it was about; `said` the sentence, or what makes one
        of them."""
        found, draft, pages, change = await self.home.change(screen, what, edit, undoes, trusted)
        if change is None:
            return Answer('Nothing changed: it was like this already.', {'screen': self.home.name(found)})
        await self.home.publish()
        words = said(draft, pages) if callable(said) else said
        return Answer(f'{words} {self.home.on_glass(found)}', self.told(found, draft, pages or [], change))

    def told(self, found, draft, pages, change):
        """The screen, the change's id for undo, the tiles that changed with what they do, and a drawing of the pages."""
        tiles = {tile['id']: tile for _, page in form.tiles_out(draft.layout, draft.grid, self.ha) for tile in page}
        touched = [tiles[tile['id']] for tile in draft.touched if tile['id'] in tiles]
        out = {'screen': self.home.name(found), 'change': change, **({'notes': draft.notes} if draft.notes else {}), **({'tiles': touched} if touched else {})}
        pages = [*pages, *draft.made_pages]
        there = [page for page in draft.pages if any(page is one for one in pages)] or [page for page in draft.pages if page['id'] in {one['id'] for one in pages}]
        out['pages'] = [{'number': draft.pages.index(page) + 1, 'id': page['id'], 'title': form.title_of(page), 'map': form.drawing(page, draft.grid),
                         **({'ideas': offers} if (offers := ideas(draft, page, draft.touched)) else {})} for page in there]
        return out


class Tiles(Writer):
    def tools(self):
        return [
            Tool('add_tiles', 'Add tiles', f'Put one or more new tiles on a page. Name just the entity and Tessera gives it the best look the free room holds (a lamp with its slider); the answer shows which. A tile without a row and column takes the first free place, in `section` when that is named. {PRESS}',
                 self.add, {'screen': SCREEN, 'page': text('The page: its id (best), title or number. Left out: the first page with room.'),
                            'section': text('The section they go in, by its title or id; console or sidebar for these.'), 'tiles': several('The tiles, in their order.', NEW_TILE)}, ('tiles',)),
            Tool('update_tiles', 'Change tiles', f'Change the name, size, look or behaviour of tiles that are on a screen. What you leave out stays as it is; an option in `reset` '
                 f'goes back to its default. {PRESS}', self.update,
                 {'screen': SCREEN, 'page': text('Only look on this page.'), 'tiles': several('The tiles, each with what changes.', thing(TILE_WORDS, ('tile',), **{
                     'tile': text(REF), 'reset': several('Options to take off the tile, such as "icon" or "button".', text('An option.')), **TILE}))}, ('tiles',), again=True),
            Tool('move_tiles', 'Move tiles', 'Move tiles to another place, section or page, also several at once: they may trade places. Without a row and column a tile takes the '
                 'first free place there.', self.move,
                 {'screen': SCREEN, 'tiles': several('The moves.', thing('', ('tile',), tile=text(REF), page=text('The page it goes to; left out, the page it is on.'),
                                                                        row=number('The row from 1.', 1), column=number('The column from 1.', 1),
                                                                        section=text('The section it goes in; console or sidebar too.'), swap_with=text('Trade places with this tile instead.')))}, ('tiles',), again=True),
            Tool('remove_tiles', 'Remove tiles', 'Take tiles off a screen. The entity itself stays in Home Assistant. `undo` brings them back.', self.remove,
                 {'screen': SCREEN, 'page': text('Only look on this page.'), 'tiles': several('The tiles.', text(REF))}, ('tiles',), destroys=True),
        ]

    async def add(self, tiles, screen=None, page=None, section=None):
        some(tiles)
        tiles, homes = looks.own(tiles), {}

        def edit(draft):
            pages = []
            into = draft.page(page) if page else None
            inside = None
            if section:
                into, inside = draft.section(section, into)
            for data in in_order(tiles):
                # The page its plainest look goes to stays the page while a better one is looked for.
                there = into or (draft.page(homes[id(data)]) if homes.get(id(data)) in draft.ids() else draft.page_with_room(data))
                homes[id(data)] = there['id']
                draft.put(there, data, inside)
                pages.append(there)
            return pages
        await looks.dress(self.home, screen, tiles, edit)
        return await self.write(screen, f'Added {count(tiles)}', edit, f'Added {count(tiles)}.')

    async def update(self, tiles, screen=None, page=None):
        some(tiles)

        def edit(draft):
            pages = []
            for data in tiles:
                there, tile = draft.tile(data['tile'], draft.page(page) if page else None)
                change = {key: value for key, value in data.items() if key not in ('tile', 'reset')}
                for option in data.get('reset') or []:
                    change.setdefault(option, None)
                if not change:
                    raise Refused('Say what changes: an option with its value, or one in `reset`.')
                draft.change(there, tile, change)
                pages.append(there)
            return pages
        return await self.write(screen, f'Changed {count(tiles)}', edit, f'Changed {count(tiles)}.')

    async def move(self, tiles, screen=None):
        some(tiles)

        def edit(draft):
            pages, moves = [], []
            for data in tiles:
                page, tile = draft.tile(data['tile'])
                if data.get('swap_with') is not None:
                    other = draft.tile(data['swap_with'])
                    if other[1] is tile:
                        raise Refused('A tile cannot trade places with itself.')
                    draft.swap((page, tile), other)
                    pages += [page, other[0]]
                    continue
                to = draft.page(data['page']) if data.get('page') is not None else page
                section = None
                if data.get('section') is not None:
                    to, section = draft.section(data['section'], to if data.get('page') is not None else None)
                if any(tile is one[1] for one in moves):
                    raise Refused(f'The tile "{data["tile"]}" is moved twice.')
                moves.append((page, tile, to, data.get('row'), data.get('column'), section))
                pages += [page, to]
            draft.move(moves)
            return pages
        return await self.write(screen, f'Moved {count(tiles)}', edit, f'Moved {count(tiles)}.')

    async def remove(self, tiles, screen=None, page=None):
        some(tiles)

        def edit(draft):
            pages, gone = [], []
            for ref in tiles:
                there, tile = draft.tile(ref, draft.page(page) if page else None)
                gone.append((there, tile))
            draft.lift(gone)
            pages += [there for there, _ in gone]
            return pages
        return await self.write(screen, f'Removed {count(tiles)}', edit, f'Removed {count(tiles)}.')


def some(tiles):
    if not tiles:
        raise Refused('Name at least one tile.')


def in_order(tiles):
    """Those that name a cell first, so the others do not take it; else as they came."""
    return sorted(tiles, key=lambda tile: tile.get('row') is None and tile.get('column') is None)


def count(tiles):
    return f'{len(tiles)} tile{"" if len(tiles) == 1 else "s"}'


__all__ = ('ANY', 'NEW_TILE', 'PAGE', 'PAGE_TILE', 'REF', 'TILE_WORDS', 'Tiles', 'Writer', 'count')
