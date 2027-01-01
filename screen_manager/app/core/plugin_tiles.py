"""A plugin's tile as the core knows it: its name (`plugin:<plugin>.<tile>`) and the shape of what it keeps. What it
shows is the plugin's (docs/PLUGINS.md)."""
import json
import math
import re


# What a plugin tile may carry: its size, colour, icon, whether a tap reaches it, and its own options (`plugin`, the
# manifest's options; checked against the manifest where the screen is known, plugins.check_tile).
PLUGIN_TILE_OPTIONS = {'size', 'background', 'icon', 'tap', 'button', 'plugin', 'plugin_entity', 'takeover'}
PLUGIN_OPTION_MAX = 32      # plugin API 0.41 (plugin_manifest.MAX_OPTIONS, the editor's PLUGIN_OPTION_MAX); 24 from 0.26
PLUGIN_TEXT_MAX = 64

# A list option's values (plugin API 0.12), and what a tile's options take together as JSON (plugin_manifest's
# MAX_MULTIPLE and OPTIONS_BYTES, the editor's PLUGIN_OPTIONS_BYTES; a test keeps them equal).
PLUGIN_LIST_MAX = 16
PLUGIN_OPTIONS_BYTES = 1600

# What a tile of a plugin the screen does not have costs (plugin_host::PLACEHOLDER_BYTES in the firmware).
PLUGIN_PLACEHOLDER_BYTES = 64

# What each plugin tile type the app knows costs, from its manifest's `memory` (plugins.Plugins keeps it up to date).
PLUGIN_MEMORY = {}


def plugin_entity(value):
    """An entity a plugin tile belongs to: any Home Assistant entity id, also of a domain Tessera draws no tile for (a
    calendar); which domains fit is the plugin's manifest's."""
    return isinstance(value, str) and len(value) <= 120 and re.fullmatch(r'[a-z0-9_]+\.[a-z0-9_]+', value) is not None \
        and not value.startswith(('screen.', 'plugin'))


def _plugin_text(value, empty=True):
    return isinstance(value, str) and (empty or value != '') and len(value) <= PLUGIN_TEXT_MAX


def _plugin_pick(value):
    """A pick of a list of choices (plugin API 0.12): {value, label}, both short texts, the value never empty."""
    return isinstance(value, dict) and set(value) <= {'value', 'label'} and _plugin_text(value.get('value'), False) \
        and _plugin_text(value.get('label', ''))


def plugin_options(value):
    """A plugin tile's own options in their stored shape: at most PLUGIN_OPTION_MAX, each a short text, a number, true/false, a pick
    {value, label}, or a list of up to 16 texts or picks (plugin API 0.12), together at most PLUGIN_OPTIONS_BYTES of
    JSON. A number that may stay empty (0.26, `optional`) is kept as no key at all. Whether a value fits its option is
    the manifest's (plugin_manifest.option_value)."""
    if not isinstance(value, dict) or len(value) > PLUGIN_OPTION_MAX:
        return False
    for key, item in value.items():
        if not isinstance(key, str) or not re.fullmatch(r'[a-z][a-z0-9_]{0,31}', key):
            return False
        if isinstance(item, list):
            if len(item) > PLUGIN_LIST_MAX or not all(_plugin_text(v, False) or _plugin_pick(v) for v in item):
                return False
        elif isinstance(item, dict):
            if not _plugin_pick(item):
                return False
        elif isinstance(item, str):
            if len(item) > PLUGIN_TEXT_MAX:
                return False
        elif isinstance(item, bool) or (isinstance(item, (int, float)) and math.isfinite(item)):
            continue
        else:
            return False
    return len(json.dumps(value, ensure_ascii=False, separators=(',', ':')).encode()) <= PLUGIN_OPTIONS_BYTES
