"""Where the robots are on their maps, for the screens that show them (vacuum_live.py, docs/MAP.md)."""
import tile_icons
import vacuum_card
import vacuum_live
import vacuum_notices
import vacuum_picture


class Vacuums:
    def boot_vacuums(self):
        # Where the robot vacuums are on their maps (vacuum_live.py), and the screens that were told and draw them there.
        self.robots_told = {}
        self.own_maps = vacuum_picture.MapPictures(self.path.parent, self.robot_map)  # floor plans of one's own, by robot and map
        self.robots = vacuum_live.Robots(self.path.parent, self.robot_asked, self.robot_drawing,
                                         lambda entity: (self.ha.states.get(entity) or {}).get('state'),
                                         lambda entity: (self.registry_index().get(entity) or {}).get('platform'), self.robot_push,
                                         own=self.own_maps, scope=lambda inbox: tuple(self.page_scope(inbox).values()))

    async def robot_loop(self):
        """A robot is asked where it is while a screen says that its map is looked at (vacuum_live.py)."""
        while True:
            request = await self.ha.robot_looks.get()
            inbox, entity = self.aliases.get(request.get('inbox'), request.get('inbox')), request.get('entity')
            if any(tile.get('entity') == entity for tile in (self.layouts.get(inbox) or {}).get('tiles', [])):
                self.robots.looked(inbox, entity)

    def vacuum_block(self, entity, device=None):
        """The `vc` block of a vacuum (vacuum_card.payload): its map, its rooms, its routines and why it stopped."""
        return vacuum_card.payload(entity, self.ha.states, device if device is not None else self.device_entries(entity), self.registry_index(),
                                   getattr(self.ha, 'areas', None), getattr(self.ha, 'floors', None), getattr(self.ha, 'state_words', None),
                                   self.device_name_of(entity), lambda icon: tile_icons.GLYPHS.get(icon[4:]) if icon.startswith('mdi:') else None)

    def robot_notices(self, entity, room=None):
        """The `nt` block of a vacuum (vacuum_notices.py): what it and its dock ask of the people in the house."""
        return vacuum_notices.payload(entity, self.robot_entries(entity), self.ha.states, getattr(self.ha, 'state_words', None),
                                      self.device_name_of(entity), room)

    async def robot_asked(self, domain, service, entity):
        result = await self.ha.request('call_service', domain=domain, service=service, service_data={}, target={'entity_id': entity}, return_response=True)
        return (result or {}).get('response') if isinstance(result, dict) else None

    def robot_map(self, entity):
        """The entity of the map a robot is on now (vacuum_card.map_entity), or None."""
        return (vacuum_card.map_entity(entity, self.device_entries(entity), self.ha.states) or {}).get('e')

    def robot_maps(self, entity):
        """How many maps a robot has: one for each floor it was taken to."""
        return vacuum_card.map_count(self.device_entries(entity), entity)

    def robot_screens(self, entity):
        """The names of the screens with a tile of this robot."""
        return [(self.screen(inbox) or {}).get('name') or layout.get('title') or inbox for inbox, layout in list(self.layouts.items())
                if any(tile.get('entity') == entity for tile in layout.get('tiles', []))]

    async def robot_drawing(self, entity):
        """(map entity, mark, vacuum_map.Drawing) of the map a robot has now, or None."""
        found = vacuum_card.map_entity(entity, self.device_entries(entity), self.ha.states)
        held = await self.snapshots.vacuum(found['e'], found['m']) if found else None
        return (found['e'], found['m'], held[0]) if held else None

    async def robot_push(self, inbox, message):
        """A robot's place to a screen. One that was not told yet (its tile went out before the place was known) gets its
        tile again first, with the map that has no robot on it."""
        if not self.robots_told.get((inbox, message['e'])):
            self.ha.dirty.add(message['e'])
            self.ha.changed.set()
            return False
        screen = self.screen(inbox)
        if not screen or not screen.get('online'):
            return False
        return await self.send_auxiliary(inbox, message, self.transport(inbox, screen), self.page_scope(inbox))
