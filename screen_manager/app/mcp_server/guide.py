"""What an assistant reads to work well with Tessera (docs/MCP.md): how to design a page, and the reference per topic. The
reference is the one the app gives anyway (claude_skill.py) and its own tables, so nothing is written down twice."""
import re

import button as button_tile
import claude_skill
import core
from mcp_server import options

DESIGN = """# A good Tessera screen

A Tessera screen hangs on a wall. Somebody walks by, looks for a second, and presses one thing. Design for that.

1. Read first: `list_screens` for the grid, `read_screen` for what is there, `find_entities` for the real ids. Never make an entity id up.
2. The first page has what is used most: the lights of the room the screen hangs in, the heating, the thing people come for. One look, one touch.
3. One page, one subject, with a short title. Three good pages beat eight full ones. Leave air: a page does not have to be full.
4. Go for the good version, not the bare one. Name only the entity and Tessera gives a new tile the best look the free room holds: a lamp with its slider, a thermostat with its keys, a player with its cover, a sensor with its graph. Say a `size` yourself only for a reason: `single` for something small, larger for what the page is about. A row reads calmest when its tiles have one size.
5. Put like with like. On a screen with room (four columns or more), sections with a title do that: Lights, Climate, Blinds. A small screen needs none.
6. Short names. In a page called Kitchen, "Kitchen ceiling light" is "Ceiling".
7. Colour is for meaning, not decoration: leave `background` out unless a tile must stand out.
8. Put things that open the house (locks, garage doors, gates, alarms) on a screen only when the person asked for them. Their buttons ask "are you sure" first by themselves; `"ask": false` is for a person who wants one tap.
9. A tile that goes to a page is `page:<page>`; every page is also reached by swiping and by the dock.
10. After writing, look at the `map` in the answer: it is the page as the glass shows it. Say in a sentence what you made, and that `undo` takes it back.

## What makes a page beautiful

- One tile leads: the thermostat, the player, the weather or a camera, larger than the rest. The others stand around it, in rows of one size.
- A page about a room: its lamps with sliders (or a light group with presets), its heating, its blinds, its music, one sensor, a scene or two. The climate or the lamps first.
- A light group is one large tile with `controls: "brightness_presets"`; `presets` gives it up to four round keys of its own, such as reading, dinner and night.
- A number that moves is a `graph` or a `meter`; a `meter` takes `segments` and `colors`, so CO2 reads green, orange, red at a glance.
- An own `icon` where the standard one says little ("sofa", "washing-machine"), and a `button` with a `hold` for a second thing: tap for the lamp, hold for the evening scene.
- The top bar carries what one always wants to see: the clock, the outside temperature.
- `describe_entity` with the screen gives the `best_looks` of an entity and every extra it has. Read it for the tile that leads the page, and offer the person what they may not know exists.
- A page that is full: say so, and propose a page of its own or a tidier one (`replace_page`) instead of squeezing.

Use `add_page` or `replace_page` to make a whole page in one call: give the tiles in reading order without rows and columns, and the places are found for you. Give rows and columns only where the place matters."""

TILES = """# Tiles

The entity of a tile is an entity of Home Assistant or one of these:

{builtin}
- `page:<page>`: goes to a page, by its id, title or number, or `page:home`
- `plugin:<plugin>.<tile>`: a tile of a plugin (`list_plugins`)

Every tile takes:

{any}

What else a tile takes depends on its entity: `describe_entity` gives the displays, the controls, the taps and every other option with its values for one entity. The table below is the overview.

{table}"""

SECTIONS = """# Sections

A section is a titled block of tiles on a page. It has a `title`, may have an `icon`, a `summary` (an entity whose state stands beside the title) and `contrast` (a darker block). Tiles stand wholly in one section or wholly outside all of them.

Two places are special, on screens that draw them: `place: "console"` is a strip of keys along the top at the right, and `place: "widgets"` a column at the left as high as the page, for a clock, the weather or an agenda. Each may be there once, and has no title.

In `add_page`, `replace_page` and `write_screen` a section has its own `tiles`. Leave its row, column, columns and rows out, and it becomes as large as its tiles need. `set_section` puts a section around tiles that are there."""

BAR = """# The top bar

At the left a page has the key to the first page and its title; at the right its items, in `top_bar` (or `items` of `set_top_bar`). An item is a word or an object:

- {words}
- an entity id, such as `sensor.outside_temperature`, or `{{"type": "entity", "entity": "...", "content": "state" | "icon", "icon": "auto" | "none" | a name, "show": ...}}`
- `{{"type": "wifi" | "battery", "content": ..., "show": ...}}`
- `{{"type": "plugin", "item": "plugin:<plugin>.<item>"}}`

Three or four items is plenty; a small screen has room for one or two beside the title."""


def part(heading):
    """One part of the app's own reference: from its heading to the next of the same level."""
    text = claude_skill.text()
    found = re.search(rf'^(#+) {re.escape(heading)}[^\n]*\n.*?(?=^\1 |^#{{1,2}} |\Z)', text, re.S | re.M)
    return found[0].strip() if found else ''


def design():
    return DESIGN


def tiles():
    names = '\n'.join(f'- `{entity}`: {name}' for entity, name in core.BUILTIN.items() if not core.page_target(entity))
    every = '\n'.join(f'- `{key}`: {words}' for key, words in options.ANY_TILE.items())
    return TILES.format(builtin=names, any=every, table=part('What a tile can do'))


def buttons():
    """The button in the words of the tools; the rest of the app's text on it is about its events."""
    text = part('Buttons')
    table = '\n'.join(line for line in text.split('\n') if line.startswith('|'))
    return f"""# Buttons, and presses of one's own

`screen.button` is a tile that is a key: `icon`, `name` and `line` (one of them at least), and `button` with what it does.

{table}

A press is an object with one of these:

- `{{"action": "scene.turn_on", "target": "scene.movie_night", "data": {{}}}}`: any action of Home Assistant, on one entity
- `{{"local": "{'" | "'.join(button_tile.LOCALS)}"}}`: the screen's own
- `{{"page": "<id, title or number>"}}`: a page; beside an `action`, the screen goes there after it

Every other tile takes `button` too, with only `tap`, `hold` and `ask`: a lamp that starts a scene when it is held. There `local` may also be `{'`, `'.join(button_tile.TILE_LOCALS)}`.

The answer of a tool says in words what each press does (`does`). Read it back to the person when it opens something."""


def sections():
    return SECTIONS


def bar():
    return BAR.format(words=', '.join(f'`{word}`' for word in (*core.HEADER_BUILTIN, 'link', 'wifi', 'battery')))


def alerts():
    return '\n\n'.join(text for text in ('# Alerts\n\n`send_alert` shows one now. For one that comes by itself, make an automation in Home Assistant that fires the event below.',
                                         part('All screens, or one'), part('Fields'), part('When an alert ends'), part('Writing the automation')) if text)


def automations():
    return '\n\n'.join(text for text in (part('Open a page on a screen'), part('Standby and brightness')) if text)


TOPICS = {'design': design, 'tiles': tiles, 'buttons': buttons, 'sections': sections, 'top_bar': bar, 'alerts': alerts, 'automations': automations}
