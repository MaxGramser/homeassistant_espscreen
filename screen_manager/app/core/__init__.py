"""What a screen is, what a tile can be and what travels between the two: rules without state, a file per subject. The rest
of the app reads all of them as `core.<name>`; a file here imports from its neighbours above it in this list, never
back.
"""
from core.versions import *  # noqa: F401,F403  the firmware's version, and which one brought what
from core.grid import *  # noqa: F401,F403  the cells of a page, and where a tile may stand
from core.tiles import *  # noqa: F401,F403  the types, faces, taps and controls of a tile
from core.plugin_tiles import *  # noqa: F401,F403  a plugin's tile, as far as the core knows it
from core.release import *  # noqa: F401,F403  the app's channel and the release a screen builds from
from core.top_bar import *  # noqa: F401,F403  the items at the top of a page
from core.screens import *  # noqa: F401,F403  a screen's board, shape and features
from core.memory_cost import *  # noqa: F401,F403  what a layout takes of a screen's memory
from core.settings import *  # noqa: F401,F403  what a screen can be set to
from core.actions import *  # noqa: F401,F403  a Home Assistant action on a tap
from core.needs import *  # noqa: F401,F403  the oldest firmware a layout works on
from core.option_rules import *  # noqa: F401,F403  the options of a tile
from core.layout import *  # noqa: F401,F403  a layout, checked
from core.tile_events import *  # noqa: F401,F403  a tile added, moved or removed by an event
from core.snapshot import *  # noqa: F401,F403  a layout as Home Assistant reads it
from core.moments import *  # noqa: F401,F403  a moment as a screen gets it
from core.weather_readings import *  # noqa: F401,F403  the days, the hours and the sky of a weather tile
from core.device_readings import *  # noqa: F401,F403  a robot's modes, a cover's battery
from core.media_readings import *  # noqa: F401,F403  a player's track and cover
from core.readings import *  # noqa: F401,F403  what a tile says beyond its state, a row per type
from core.messages import *  # noqa: F401,F403  the messages a screen gets
from core.alerts import *  # noqa: F401,F403  an alert on a screen
from core.discovery import *  # noqa: F401,F403  the screens and entities of a Home Assistant
from core.installation import *  # noqa: F401,F403  the YAML of a new screen
from drawn_text import one_mu, short, STEERING, words  # noqa: F401  (others read them from here)
