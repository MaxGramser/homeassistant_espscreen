"""Every option of a tile in words, with the values it takes from where the app itself has them (docs/MCP.md). What is allowed
is core/option_rules.py's to say; this only tells it, so an assistant asks for the right thing the first time.

The names are those of Home Assistant's tile events (core/tile_events.py TILE_EVENT_OPTIONS) and, for what an event does
not take, those the app keeps them under. tests/test_mcp_tools.py holds that none is missing here."""
import button as button_tile
import calendar_feed
import camera_card
import catalogue
import core
import meter
import todo_feed

# What a tile event does not take and a tool does.
MORE = ('sub', *core.MAP_OWN, 'camera', 'guard', 'template', 'call_to', 'call_kind', 'takeover', 'plugin', 'plugin_entity')
# Another word for an option: `color` is the tile's background, `line` words of one's own on the second line.
ALSO = {'color': 'background', 'line': 'sub'}
# What the app keeps on a tile and nobody sets there.
NEVER = ('send_after',)

ANY_TILE = {
    'size': 'single, wide (2 cells side by side), tall (2 above each other), square (2 by 2), full (the whole page, alone on it), '
            'or columns x rows such as "3x2" where the grid holds it',
    'icon': 'an icon by its name, such as "sofa" (tool find_icons), or "auto"',
    'background': 'a pastel colour for the tile (also called color)',
    'tap': 'what a tap does: auto (what fits the entity), detail (its card), toggle, none, or action (with `action`)',
    'action': 'a Home Assistant action on a tap, on the tile\'s own entity: {"action": "cover.set_cover_position", "data": {"position": 50}}',
    'button': 'a tap and a hold of one\'s own: {"tap": PRESS, "hold": PRESS, "ask": true}. See guide topic "buttons"',
    'sub': 'the second line: auto, none, "text:<words>", or "attr:<attribute>" for a value of the entity (also: line, for words of one\'s own)',
    'name_scroll': 'off: a name too long ends in dots instead of rolling by',
    'sub_scroll': 'off: the same for the second line',
}
BY_KIND = {
    'display': 'how the tile draws itself',
    'controls': 'what can be operated on the tile itself; it needs two cells side by side',
    'inline': 'slider: a small slider on the tile',
}
SENSOR = {
    'history_hours': 'hours in the graph',
    'meter': 'the look of display "meter"', 'min': 'the low end of the meter', 'max': 'the high end of the meter',
    'segments': 'how many colours the meter has', 'colors': 'its colours, one per segment, such as ["green", "orange", "red"]',
    'thresholds': 'where each next colour starts, one less than there are segments',
}
PICTURE = {'refresh': 'seconds between pictures of display "live"; 0 for the screen\'s own pace', 'fit': 'fill cuts the picture to the tile, contain shows it whole',
           'overlay': 'none: no name on the picture'}
MAP = {'map': 'who else is on the map: a list of person or device_tracker entities', 'framing': 'what the map keeps in view',
       'distance': 'how far the map looks', 'follow': 'on the Map tile: everyone, or only those in `map`', 'markers': 'how people are drawn',
       'names': 'names beside the markers', 'zones': 'the zones of Home Assistant', 'streets': 'the streets', 'look': 'the map\'s look'}
DOMAIN = {
    'light': {'presets': 'up to four round keys, each {"brightness": 1-100} with "kelvin", or with "hue" and "saturation", or "effect"',
              'preset_levels': 'true: each preset shows its brightness'},
    'cover': {'tilt_open': 'the position at which the slats stand open', 'cover_kind': 'what hangs there', 'closes': 'the edge it closes from',
              'cover_look': 'how it is drawn', 'fabric': 'the colour of its cloth'},
    'lock': {'guard': 'confirm: a second tap unlocks; lock_only: the tile can only lock'},
    'climate': {'sub': 'also "show:" with any of mode, action, target, now, such as "show:target,now"'},
    'water_heater': {'sub': 'also "show:" with any of mode, target, now'},
    'sensor': SENSOR, 'image': PICTURE, 'person': MAP,
    'camera': {**PICTURE, 'camera': 'its keys: {"tile": "none", "move" or "move_privacy", "panel": false, "hide": [parts]}'},
    'media_player': {'play': 'what display "favorite" plays, as Home Assistant\'s media library names it: {"id", "type", "title"}',
                     'speaker': 'the speaker a favourite plays on, by its name in source_list; "any" for the one in use',
                     'shuffle': 'a favourite\'s own shuffle', 'repeat': 'a favourite\'s own repeat',
                     'takeover': 'false: at size full its cover does not fill the whole screen'},
    'calendar': {'calendars': 'more calendars on this card', 'style': 'the look', 'start_view': 'the first view of its full screen',
                 'week_start': 'the day a week starts', 'hours': 'the hours of the week view, such as [8, 18]', 'week_numbers': 'true: week numbers',
                 'ahead': 'days to look ahead, 1 to 31', 'soon': 'minutes before an event starts that it counts as soon',
                 'all_day': 'false: without all-day events', 'tentative': 'false: without tentative events', 'private': 'false: without private events',
                 'words': 'only events with one of these words', 'hide_words': 'no event with one of these words', 'places': 'only events at one of these places',
                 'book_on': 'the calendar a booking on the screen goes to, or "none"', 'book_place': 'the place of a booking', 'book_title': 'the title of a booking'},
    'todo': {'todo_order': 'the order of the items', 'todo_completed': 'false: without what is done', 'todo_due': 'false: without dates',
             'todo_add': 'false: no adding on the screen', 'todo_suggest': 'false: no suggestions', 'todo_clear': 'false: no clearing of what is done'},
}
BUILT_IN = {
    'screen.clock': {'display': 'the face of the clock', 'seconds': 'true: with seconds, on a face that has them'},
    'screen.nightstand': {'keys': 'up to three keys under the time: [{"entity", "name", "icon", "tap", "action", "guard"}]'},
    'screen.text': {'template': 'text with Home Assistant templates; # for a heading, - for a bullet, **bold**, :good[..], :alert[..], | for a table'},
    'screen.map': MAP, 'screen.energy': {'flow': 'how power moves along a line'},
    'screen.call': {'call_to': 'who it calls', 'call_kind': 'the kind of call'},
    'screen.button': {'button': 'what it does and how it looks; required. See guide topic "buttons"', 'line': 'words under its name'},
}
PLUGIN = {'plugin': 'the plugin tile\'s own options (tool list_plugins says which)', 'plugin_entity': 'the entity a plugin tile belongs to',
          'takeover': 'false: over the whole page it still leaves the top bar'}

# What some options are without being set, beside the first of their values: such a value is never kept.
STARTS = {'guard': core.LOCK_GUARDS[0], 'flow': core.ENERGY_FLOWS[0], 'tilt_open': core.COVER_TILT_OPEN[0], 'meter': meter.STYLES[0],
          'segments': 1, 'history_hours': catalogue.TILE['history_hours'][0], 'refresh': core.LIVE_REFRESH_DEFAULT,
          'todo_order': todo_feed.ORDERS[0], 'style': calendar_feed.STYLES[0], 'start_view': calendar_feed.START_VIEWS[0],
          'week_start': calendar_feed.WEEK_STARTS[0], 'ahead': calendar_feed.AHEAD_DEFAULT}
ON = ('all_day', 'tentative', 'private', *(key for key, value in todo_feed.DEFAULTS.items() if value is True))


def known():
    """Every name a tile takes in a tool."""
    return {*core.TILE_EVENT_OPTIONS, *MORE, 'action', 'data'}


def words():
    """{option: what it is}, every one of them."""
    found = {**ANY_TILE, **BY_KIND, **PLUGIN}
    for table in (*DOMAIN.values(), *BUILT_IN.values()):
        found = {**table, **found}
    return found


def fixed(domain):
    """{option: [values]} for the options with a fixed list of values, for tiles of this domain."""
    out = {'background': list(core.TILE_BACKGROUNDS), 'name_scroll': ['on', 'off'], 'sub_scroll': ['on', 'off']}
    if domain == 'cover':
        out |= {'tilt_open': list(core.COVER_TILT_OPEN), **{key: list(values) for key, values in core.COVER_DRAWN.items()}}
    elif domain == 'lock':
        out['guard'] = list(core.LOCK_GUARDS)
    elif domain == 'sensor':
        out |= {'history_hours': list(catalogue.TILE['history_hours']), 'meter': list(meter.STYLES), 'segments': list(meter.SEGMENTS),
                'colors': list(meter.COLORS)}
    elif domain in core.CAMERA_DOMAINS:
        out |= {'refresh': list(core.LIVE_REFRESH), **{key: list(values) for key, values in core.PICTURE_OPTIONS.items()}}
        if domain == 'camera':
            out['camera.hide'] = list(camera_card.ROLES)
    elif domain == 'person':
        out |= {key: list(values) for key, values in core.MAP_OPTIONS.items() if key != 'follow'}
    elif domain == 'media_player':
        out |= {'shuffle': list(core.FAVORITE_SHUFFLES), 'repeat': list(core.FAVORITE_REPEATS)}
    elif domain == 'calendar':
        out |= {'style': list(calendar_feed.STYLES), 'start_view': list(calendar_feed.START_VIEWS), 'week_start': list(calendar_feed.WEEK_STARTS)}
    elif domain == 'todo':
        out['todo_order'] = list(todo_feed.ORDERS)
    return out


def of_builtin(entity):
    """What one of the screen's own tiles takes: {option: words}, {option: [values]}."""
    values = {'background': list(core.TILE_BACKGROUNDS)}
    if entity == 'screen.clock':
        values |= {'display': list(core.DISPLAYS['screen']), 'seconds (on faces)': list(core.CLOCK_SECONDS)}
    elif entity == core.MAP_TILE:
        values |= {key: list(options) for key, options in core.MAP_OPTIONS.items()}
    elif entity == core.ENERGY_TILE:
        values['flow'] = list(core.ENERGY_FLOWS)
    elif entity == button_tile.ENTITY:
        values |= {'button.color': list(button_tile.COLORS), 'button.align': list(button_tile.ALIGNS), 'button.size': list(button_tile.SIZES)}
    base = {key: ANY_TILE[key] for key in ('size', 'icon', 'background')}
    return {**base, **BUILT_IN.get(entity, {})}, values


# A light's preset by whole words, and as the screen keeps it (light_presets.py).
PRESET = {'brightness': 'b', 'kelvin': 'k', 'hue': 'h', 'saturation': 's', 'effect': 'fx', 'settings': 'rw'}


def preset_in(value):
    return [{PRESET.get(key, key): item for key, item in one.items()} if isinstance(one, dict) else one for one in value] \
        if isinstance(value, list) else value


def preset_out(value):
    whole = {short: word for word, short in PRESET.items()}
    return [{whole.get(key, key): item for key, item in one.items()} for one in value]

