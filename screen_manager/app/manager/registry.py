"""What Home Assistant's registries say of an entity: its device, what else that device has, and the entities a tile
follows."""
import calendar_feed
import camera_card
import cover_groups
import energy_flow
import light_effects
import light_groups
import map_card
import screen_saver
import speakers
import vacuum_card
import vacuum_notices
from core import ENERGY_TILE, plugin_tile
from page_layout import bar_items, FORMAT as PAGE_FORMAT


class Registry:
    def boot_registry(self):
        self._watched_key, self._watched = None, set()

    # ----- Where a player plays (speakers.py) -----
    def platform_lookup(self, entity):
        lookup = getattr(self.ha, 'platform_of', None)
        return lookup(entity) if lookup else None

    def registry_index(self):
        """Entity registry by id (display precision, entity category); rebuilt only when HA delivers a new registry."""
        registry = getattr(self.ha, 'registry', [])
        if self._registry_source is not registry:
            self._registry_source, self._registry_index = registry, {item['entity_id']: item for item in registry}
        return self._registry_index

    def device_has(self, entity, what):
        """Whether the device of `entity` has `what` a control may need of it (catalogue `needs: device`): a vacuum's map
        (an image or camera entity on it) or its routines (buttons that run something)."""
        if not entity.startswith('vacuum.'):
            return True
        device = self.device_entries(entity)
        if what == 'map':
            return vacuum_card.map_entity(entity, device, self.ha.states) is not None
        if what == 'routines':
            return bool(vacuum_card.routines(entity, device, self.ha.states, getattr(self.ha, 'state_words', None), self.device_name_of(entity)))
        return True

    def device_entries(self, entity):
        """Registry entries on the device of `entity` (itself included); the index follows the registry object."""
        registry = getattr(self.ha, 'registry', [])
        if getattr(self, '_devices_source', None) is not registry:
            by_device = {}
            for item in registry:
                if item.get('device_id'):
                    by_device.setdefault(item['device_id'], []).append(item)
            self._devices_source, self._by_device = registry, by_device
        device = self.registry_index().get(entity, {}).get('device_id')
        return self._by_device.get(device, []) if device else []

    def robot_entries(self, entity):
        """Registry entries of a robot vacuum and of its dock, which some integrations make a device of its own: one that
        hangs under the robot's (`via_device_id`), or Roborock's, whose identifier is the robot's with `_dock` behind it."""
        own = self.device_entries(entity)
        devices = [item for item in getattr(self.ha, 'devices', None) or () if isinstance(item, dict)]
        robot_id = self.registry_index().get(entity, {}).get('device_id')
        robot = next((item for item in devices if robot_id and item.get('id') == robot_id), None)
        if not robot:
            return own
        docks = {(link[0], f'{link[1]}_dock') for link in robot.get('identifiers') or () if len(link) == 2}
        more = [item['id'] for item in devices if item.get('id') and item['id'] != robot_id and
                (item.get('via_device_id') == robot_id or any(tuple(link) in docks for link in item.get('identifiers') or ()))]
        return [*own, *(entry for device in more for entry in self._by_device.get(device, ()))]

    def related_entities(self, tile, inbox=None):
        """Entities a card reads besides its own: a vacuum's cleaning mode and water selects and its battery sensor, a
        cover's battery sensor, the entities a plugin tile's entity options chose. `inbox`: the screen it is on, whose
        own plugin of that id says what its options are."""
        from core import cover_related, vacuum_related
        # A plugin tile that belongs to an entity (docs/PLUGINS.md) is sent again when that entity changes, and when one
        # its entity options chose does (plugin API 0.15).
        if plugin_tile(tile['entity']):
            plugin, tile_id = plugin_tile(tile['entity'])
            entry = self.plugins.known(plugin, inbox)
            kind = entry.tile(tile_id) if entry else None
            options = tile.get('options') or {}
            chosen = self.plugins.values_of(entry, kind, options.get('plugin')) if kind else {}
            entity = options.get('plugin_entity')
            return tuple(dict.fromkeys((([entity] if entity else []) + list(self.plugins.option_entities(kind, chosen)))))
        if tile['entity'].startswith('vacuum.'):
            device = self.device_entries(tile['entity'])
            return tuple(dict.fromkeys((*vacuum_related(tile['entity'], device, self.ha.states).values(),
                                        *vacuum_card.related(tile['entity'], device, self.ha.states),
                                        *vacuum_notices.related(self.robot_entries(tile['entity']), self.ha.states))))
        if tile['entity'].startswith('camera.'):
            return tuple(camera_card.related(tile['entity'], self.device_entries(tile['entity']), tile.get('options')))
        if tile['entity'].startswith('cover.'):
            # Its device's battery, and a group's covers (its page, firmware 0.57.0).
            return (tuple(cover_related(tile['entity'], self.device_entries(tile['entity']), self.ha.states).values()) +
                    tuple(cover_groups.cover_ids(tile['entity'], self.ha.states)))
        # A map (app 0.4.33) is drawn from everyone on it and the zones around them: a move or a zone's edit reaches
        # its movement mark only through this.
        if (tile.get('options') or {}).get('display') == 'map':
            # The map tile following everyone reads every person and tracker: one that gets a place joins the map.
            everyone = tile['entity'] == map_card.MAP_TILE and map_card.options_of(tile)['follow'] == 'everyone'
            followed = (tuple(e for e in self.ha.states if isinstance(e, str) and e.split('.')[0] in ('person', 'device_tracker'))
                        if everyone else tuple(map_card.shown(tile, self.ha.states)))
            return tuple(e for e in followed if e != tile['entity']) + tuple(e for e in self.ha.states if isinstance(e, str) and e.startswith('zone.'))
        # The energy card (app 0.4.77) reads every sensor of the Energy settings.
        if tile['entity'] == ENERGY_TILE:
            return tuple(energy_flow.related_entities(self.energy_prefs()))
        # A calendar card (firmware 0.56.0) follows every calendar it shows.
        if tile['entity'].startswith('calendar.'):
            return tuple(calendar_feed.calendars_of(tile)[1:])
        if tile['entity'].startswith('media_player.'):
            # The speakers of its menu: who it groups with, the speakers that play its library, and the one it follows.
            entity = tile['entity']
            related = set(speakers.group_mates(entity, self.ha.states, self.platform_lookup)) | set(self.account_holders(entity))
            output = self.outputs.get(entity)
            if output:
                related |= set(speakers.members(output, self.ha.states))
            return tuple(sorted(related - {entity}))
        if tile['entity'].startswith('light.'):
            # The selects and numbers of its device (effects page), and a group's lamps (lamp page, app 0.3.16).
            return (tuple(light_effects.related(tile['entity'], self.device_entries(tile['entity']), self.ha.states)) +
                    tuple(light_groups.lamp_ids(tile['entity'], self.ha.states)))
        return ()

    def device_name_of(self, entity):
        """The name of the entity's device as Home Assistant shows it (the user's name first), or None."""
        device = self.registry_index().get(entity, {}).get('device_id')
        for item in getattr(self.ha, 'devices', None) or ():
            if isinstance(item, dict) and item.get('id') == device:
                return item.get('name_by_user') or item.get('name')
        return None

    def watched_entities(self):
        """Entities whose state changes matter: tiles on any layout plus the screens' own diagnostics.

        Cached per (registry, layouts, the lamps of the light groups and the covers of the cover groups on them): the first
        two are replaced as whole objects when they change; a group's members live in its state."""
        groups = tuple((tile['entity'], tuple(light_groups.lamp_ids(tile['entity'], self.ha.states) or cover_groups.cover_ids(tile['entity'], self.ha.states)))
                       for layout in self.layouts.values() for tile in layout['tiles'] if tile['entity'].startswith(('light.', 'cover.')))
        # The speakers a player's menu lists change with what this app started and the libraries it read.
        media = (tuple(sorted(self.outputs.items())), tuple(sorted(e for e, known in self.accounts.items() if known[1])))
        savers = tuple(sorted(e for choice in self.savers.choices.values() for e in screen_saver.entities(choice, self.ha.states)))
        # Every alarm panel: a screen may wake for one it has on no tile (alarm_screens).
        alarms = tuple(self.alarm_screens.panels(self.ha.states))
        key = (id(getattr(self.ha, 'registry', [])), id(self.layouts), groups, media, savers, id(self.energy_prefs()), alarms)
        if key != self._watched_key:
            watched = {tile['entity'] for layout in self.layouts.values() for tile in layout['tiles']}
            watched |= {item['entity'] for record in self.store.records().values() if record['format'] == PAGE_FORMAT
                        for page in record['layout']['pages'] for item in bar_items(page) if item['type'] == 'entity'}
            watched |= {item['entity_id'] for item in self.screen_registry()}
            watched |= {eid for inbox, layout in self.layouts.items() for tile in layout['tiles'] for eid in self.related_entities(tile, inbox)}
            watched |= {eid for device in self.setting_index().values() for eid in device.values()}
            watched |= set(savers)
            watched |= set(alarms)
            self._watched_key, self._watched = key, watched
        return set(self._watched)
