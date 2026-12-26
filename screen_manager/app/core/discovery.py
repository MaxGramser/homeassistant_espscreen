"""The screens and entities of a Home Assistant: which devices are screens, by the entities they bring, and every entity a
tile can show."""
import re
from pathlib import Path

import tile_icons
from i18n import english, t
from core.moments import epoch
from core.screens import (FEATURES_TEXT, NAME_DEVICE_NAME, NAME_GUITION_TYPE, NAME_IP_ADDRESS, NAME_SCREEN_BOARD,
                          NAME_SCREEN_CHIP, NAME_SCREEN_FEATURES, NAME_SCREEN_FIRMWARE, NAME_SCREEN_FLASH,
                          NAME_SCREEN_LANGUAGE, NAME_SCREEN_LAYOUT, NAME_TILE_SETTINGS, parse_shape,
                          SCREEN_ENTITY_NAMES, SHAPE_TEXT, SHAPES)
from core.tiles import entity_id
from core.top_bar import header_entity
from core.versions import known_firmware


def entity_slug(name):
    """The end of an entity id Home Assistant derives from an entity name (ASCII names)."""
    return re.sub(r'[^a-z0-9]+', '_', str(name).lower()).strip('_')


# An inbox entity id is text.<device>_tile_settings, or text.<device>_tegelinstellingen before firmware 0.2.34.
INBOX_SUFFIXES = tuple('_' + entity_slug(name) for name in NAME_TILE_SETTINGS)


def inbox_prefix(entity):
    """The device part of an inbox entity id ('office_1' for text.office_1_tile_settings), or None."""
    if isinstance(entity, str) and entity.startswith('text.'):
        for suffix in INBOX_SUFFIXES:
            if entity.endswith(suffix) and len(entity) > len('text.') + len(suffix):
                return entity[len('text.'):-len(suffix)]
    return None


def name_clash(node, friendly, taken):
    """Why a new screen cannot carry this name, or None (app 0.2.123).

    Home Assistant cannot tell two devices of one name apart. It names a device's actions after the ESPHome node
    (`esphome.<node>_screen_message`, the one this app hands a layout to) and the start of its entity ids after the
    name the device carries (`switch.<screen>_show_home_button`, what an automation types), so a second screen of
    the same name takes the first one's actions and gets its entities numbered. `taken` is what the screens this
    app knows already carry: `nodes` their ESPHome names, `prefixes` the starts of their entity ids.
    """
    nodes = {str(name).lower() for name in taken.get('nodes') or ()}
    if isinstance(node, str) and node.strip().lower() in nodes:
        return t('addon.errors.firmware.name_taken', name=node.strip())
    prefix = entity_slug(friendly) if isinstance(friendly, str) else ''
    if prefix and prefix in {str(name) for name in taken.get('prefixes') or ()}:
        return t('addon.errors.firmware.friendly_taken', name=friendly.strip())
    return None


def device_prefixes(registry, device_id):
    """Entity id prefixes Home Assistant gave the ESPHome entities of one device: the device name when each
    entity was created. Entities whose name never changed keep the prefix an older inbox id carried."""
    prefixes = set()
    for item in registry:
        name = item.get('original_name')
        if item.get('device_id') != device_id or item.get('platform') != 'esphome' or not isinstance(name, str):
            continue
        object_id, suffix = item['entity_id'].split('.', 1)[-1], '_' + entity_slug(name)
        if len(suffix) > 1 and object_id.endswith(suffix) and len(object_id) > len(suffix):
            prefixes.add(object_id[:-len(suffix)])
    return prefixes


def screen_items(registry):
    """The ESPHome entities that describe a screen; the subset `discover_screens` needs."""
    return [item for item in registry if item.get('platform') == 'esphome' and item.get('original_name') in SCREEN_ENTITY_NAMES]


def discover_screens(registry, states, devices, areas):
    """Paired screens: every enabled ESPHome inbox with the diagnostics of its device."""
    device_map = {d['id']: d for d in devices}
    area_map = {a['area_id']: a['name'] for a in areas}
    versions = {item.get('device_id'): states.get(item['entity_id'], {}).get('state', 'unknown') for item in registry
                if item.get('platform') == 'esphome' and item.get('original_name') in NAME_SCREEN_FIRMWARE}
    boards = {item.get("device_id"): "guition" for item in registry
              if item.get("platform") == "esphome" and item.get("original_name") in NAME_GUITION_TYPE}
    def diagnostic(names, pattern):
        found = {}
        for item in registry:
            if item.get('platform') == 'esphome' and item.get('original_name') in names:
                value = states.get(item['entity_id'], {}).get('state', '')
                # A screen that restarts reports "unavailable", which reads like a device name.
                if isinstance(value, str) and value not in ('unknown', 'unavailable') and re.fullmatch(pattern, value):
                    found[item.get('device_id')] = value
        return found
    # The screen's own word about its board wins over the Guition-only sensor; anything this app has never
    # heard of is ignored, so a screen cannot name a board that has no shape here.
    told = {device: board for device, board in diagnostic(NAME_SCREEN_BOARD, r'[a-z0-9][a-z0-9-]{0,30}').items()
            if board in SHAPES}
    boards.update(told)
    hinted = set(boards) - set(told)
    nodes = diagnostic(NAME_DEVICE_NAME, r'[a-z0-9][a-z0-9-]{0,30}')
    shapes = diagnostic(NAME_SCREEN_LAYOUT, SHAPE_TEXT)
    # What the screen says its backlight can do (firmware 0.2.99): nothing here for older firmware, and nothing
    # while it is offline either, which is when the board's row in boards.json decides (features_of).
    features = diagnostic(NAME_SCREEN_FEATURES, FEATURES_TEXT)
    # What a screen with 4 MB of flash says about its partition table (app 0.4.56); nothing for every other screen.
    flash = diagnostic(NAME_SCREEN_FLASH, r'[a-z][a-z_]{0,15}')
    chips = diagnostic(NAME_SCREEN_CHIP, r'ESP32(-[A-Z0-9]+)? v\d{1,2}\.\d{1,2}')
    addresses = diagnostic(NAME_IP_ADDRESS, r'\d{1,3}(\.\d{1,3}){3}')
    languages = diagnostic(NAME_SCREEN_LANGUAGE, r'[a-z]{2,3}(-[A-Za-z0-9]{2,8})?')
    # Firmware from before the languages (0.2.75 and older) has no such sensor: it speaks English, with fewer letters.
    speaks = {item.get('device_id') for item in registry
              if item.get('platform') == 'esphome' and item.get('original_name') in NAME_SCREEN_LANGUAGE}
    # Tessera's firmware has had "Screen layout" and "Screen board" together since 0.2.80. A device with the first and not
    # the second speaks the protocol from a firmware of another project (TECHO5 on an Echo Show): nothing here builds it.
    # The registry decides and not the states, so a screen that is away is judged the same.
    having = lambda names: {item.get('device_id') for item in registry
                            if item.get('platform') == 'esphome' and item.get('original_name') in names}
    foreign = having(NAME_SCREEN_LAYOUT) - having(NAME_SCREEN_BOARD)
    screens = []
    for item in registry:
        eid = item['entity_id']
        if not (item.get('platform') == 'esphome' and eid.startswith('text.') and item.get('original_name') in NAME_TILE_SETTINGS and not item.get('disabled_by')):
            continue
        device = device_map.get(item.get('device_id'), {})
        state = states.get(eid, {})
        area = area_map.get(item.get('area_id') or device.get('area_id'), '')
        firmware = versions.get(item.get('device_id'), 'unknown')
        screens.append({'id': eid, 'name': device.get('name_by_user') or device.get('name') or eid,
                        'device_id': item.get('device_id'),
                        'firmware': firmware,
                        # What feature gates go by: the sensor, or Home Assistant's device registry while the screen is
                        # offline or restarting (app 0.2.78).
                        'firmware_known': known_firmware(firmware, device.get('sw_version')),
                        'board': boards.get(item.get('device_id'), 'unknown'),
                        # Whether that board is only the old Guition sensor's guess (board_of puts the YAML before it).
                        'board_hinted': item.get('device_id') in hinted,
                        # Runs a firmware of another project: no update of ours is one for it (updates.py state_for).
                        'other_firmware': item.get('device_id') in foreign,
                        # What the screen says it looks like (firmware 0.2.80): the canvas and the cells of a
                        # page. The editor draws its mockup from this instead of guessing from the board.
                        # (`layout` is taken: that is the screen's tiles.)
                        'shape': parse_shape(shapes.get(item.get('device_id'))),
                        # What this screen can do with its backlight, in its own words (firmware 0.2.99).
                        'features': features.get(item.get('device_id')),
                        'flash': flash.get(item.get('device_id')),
                        'chip': chips.get(item.get('device_id')),
                        'node': nodes.get(item.get('device_id')), 'ip': addresses.get(item.get('device_id')),
                        'language': languages.get(item.get('device_id')),
                        'language_sensor': item.get('device_id') in speaks,
                        'device': device.get('name') or '',
                        'area': area, 'online': state.get('state') not in (None, 'unknown', 'unavailable'),
                        # What the screen reports (a word of the firmware's protocol), or ours in English, which the editor
                        # shows in its own language (app 0.2.90).
                        'status': state.get('state', english('screen.settings.not_connected'))})
    return screens


def unavailable_since(state):
    """Since when Home Assistant has had no word from an unavailable entity (its last_changed, in seconds), for the editor
    to tell a moment away from a tile that has shown nothing for a while; nothing for any other state."""
    since = epoch(state.get('last_changed')) if state.get('state') == 'unavailable' else None
    return {'unavailable_since': since} if since is not None else {}


def kind_words(entity_id, attributes, word_sets):
    """What an entity measures or is, for the library's search: its device class ("temperature") and Home Assistant's own
    name of it in each language the app holds ("Temperatuur"), so a sensor is found by what it is whatever it is called."""
    device_class = attributes.get('device_class') if isinstance(attributes, dict) else None
    if not isinstance(device_class, str) or not device_class:
        return ''
    key = f"component.{entity_id.split('.', 1)[0]}.entity_component.{device_class}.name"
    return ' '.join(dict.fromkeys([device_class.replace('_', ' '), *(words[key] for words in word_sets if isinstance(words.get(key), str))]))


def discover(registry, states, devices, areas, word_sets=()):
    """(screens, entities): the paired screens and every entity a tile or the top bar can show. `word_sets` are Home
    Assistant's words per language (kind_words)."""
    device_map = {d['id']: d for d in devices}
    area_map = {a['area_id']: a['name'] for a in areas}
    screens = discover_screens(registry, states, devices, areas)
    entities = []
    for item in registry:
        eid = item['entity_id']
        tile = entity_id(eid)
        if not (tile or header_entity(eid)) or item.get('disabled_by'):
            continue
        device = device_map.get(item.get('device_id'), {})
        state = states.get(eid, {})
        area = area_map.get(item.get('area_id') or device.get('area_id'), '')
        entities.append({'id': eid, 'name': state.get('attributes', {}).get('friendly_name') or item.get('name') or item.get('original_name') or eid,
                         'device': device.get('name_by_user') or device.get('name') or '', 'area': area,
                         'state': state.get('state', 'unavailable'),
                         'icon': tile_icons.ha_icon(state.get('attributes')) or tile_icons.default_glyph(eid, state.get('state'), state.get('attributes'), item),
                         # Top-bar-only domains (a phone's tracker, a lock) stay out of the tile picker.
                         **({'words': words} if (words := kind_words(eid, state.get('attributes'), word_sets)) else {}),
                         **({} if tile else {'tile': False}), **unavailable_since(state),
                         # What Home Assistant's device page puts apart from the controls: a setting (Configuration) or
                         # a reading for diagnosis, and an entity hidden there. The library shows them as extras.
                         **({'category': category} if (category := item.get('entity_category')) in ('config', 'diagnostic') else {}),
                         **({'hidden': True} if item.get('hidden_by') else {})})
    # YAML entities may not have an entity-registry entry. Their icon is the one the screen gets (tile_icon): Home
    # Assistant's own, else the one its frontend shows for the state, as for a registered entity (app 0.4.90; before, a
    # player or a lock of YAML showed the power icon on the mockup and its cast or lock icon on the glass).
    registered = {e['id'] for e in entities}
    in_registry = {r['entity_id'] for r in registry}
    for eid, state in states.items():
        tile = entity_id(eid)
        if (tile or header_entity(eid)) and eid not in registered and eid not in in_registry:
            entities.append({'id': eid, 'name': state.get('attributes', {}).get('friendly_name', eid), 'device': '', 'area': '', 'state': state['state'],
                             'icon': tile_icons.ha_icon(state.get('attributes')) or tile_icons.default_glyph(eid, state.get('state'), state.get('attributes')),
                             **({'words': words} if (words := kind_words(eid, state.get('attributes'), word_sets)) else {}),
                             **({} if tile else {'tile': False}), **unavailable_since(state)})
    return screens, sorted(entities, key=lambda e: e['name'].casefold())


def home_assistant_config(folder):
    """Whether `folder` is a Home Assistant configuration (configuration.yaml, or Home Assistant's .storage): what this app
    writes there on request (the video integration, the Claude skill) reaches Home Assistant only then. An app in Docker on
    its own has a /homeassistant that is no such folder (GitHub #357)."""
    folder = Path(folder)
    return (folder / 'configuration.yaml').is_file() or (folder / '.storage').is_dir()
