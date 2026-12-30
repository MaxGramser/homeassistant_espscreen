"""What an assistant may offer a person about a page (docs/MCP.md, "An idea to offer"): the console where the page has things that are
operated by hand every day, the sidebar where it has the weather and an agenda. Only said where the screen has the room and
every tile stays on its page, worked out on a copy; nothing is changed for it."""
from mcp_server.seats import CONSOLE, SIDEBAR, WORD, Seats
from mcp_server.tool import Refused
from page_layout import sections_of

# What makes a page one for a console: two kinds of what it takes, one of these among them. Lamps alone read better as tiles.
LEADS = ('climate', 'vacuum', 'media_player')
READ = ('weather', 'calendar', 'todo')
NAMES = {'climate': 'a thermostat', 'vacuum': 'a vacuum', 'media_player': 'music', 'light': 'lamps', 'cover': 'blinds', 'lock': 'a lock',
         'weather': 'the weather', 'calendar': 'a calendar', 'todo': 'a to-do list'}
WHAT = {CONSOLE: 'a console, one band at the top with a large ring to turn for each', SIDEBAR: 'a sidebar, a calm column at the left with the time above them, to read in passing'}


def kinds_for(draft, page, place):
    """The kinds of a page's own tiles that would make this place worth it, or none."""
    found = list(dict.fromkeys(draft.entity_of(tile).split('.')[0] for tile in Seats(draft, page).loose(place)))
    if place == CONSOLE:
        return found if len(found) > 1 and any(kind in LEADS for kind in found) else []
    found = [kind for kind in found if kind in READ]
    return found if len(found) > 1 else []


def fits(draft, page, place):
    """Whether the page could have it with every tile still on it."""
    copy = draft.copy()
    try:
        copy.set_place(copy.page(page['id']), None, {'place': WORD[place]})
        copy.document()
    except (Refused, ValueError):
        return False
    return not copy.made_pages


def ideas(draft, page, touched=None):
    """The ideas for a page, each a sentence for the assistant. `touched`: only those about one of these tiles, so a change
    elsewhere on the page does not bring the same idea again."""
    out = []
    for place in (CONSOLE, SIDEBAR):
        if any(section.get('place') == place for section in sections_of(page)):
            continue
        kinds = kinds_for(draft, page, place)
        if not kinds or (touched is not None and not any(draft.entity_of(tile).split('.')[0] in kinds for tile in touched)) or not fits(draft, page, place):
            continue
        names = [NAMES[kind] for kind in kinds]
        out.append(f'This page has {", ".join(names[:-1])} and {names[-1]}, which would do well in {WHAT[place]}. Offer it in one sentence, once; '
                   f'when the person likes it, set_section with "place": "{WORD[place]}" makes it. Do not do it unasked.')
    return out
