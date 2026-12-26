"""The room New screen asked for, until Home Assistant has the screen (Home Assistant calls it an area).

Home Assistant asks in which area a new ESPHome device stands; Tessera adds a screen by itself (ha_pairing.py), so its
wizard asks it instead. The answer is kept here by the screen's ESPHome name. Once Home Assistant has the device, its
area is set once and the answer is forgotten: from then on the area is Home Assistant's, and changing it there stays.
A room that does not exist yet is only made at that moment, so a wizard someone walks away from leaves no empty area."""
import logging
import atomic

LOG = logging.getLogger(__name__)
MAX_LENGTH = 60


def same_name(name):
    """A name as Home Assistant compares two areas (helpers/normalized_name_base_registry.py): no spaces, no case."""
    return str(name or '').casefold().replace(' ', '')


def answer(value):
    """What the wizard sent, as it is kept: {'id': an area Home Assistant has} or {'name': a new one}; None for no room."""
    if not isinstance(value, dict):
        return None
    if isinstance(value.get('id'), str) and value['id'].strip():
        return {'id': value['id'].strip()[:255]}
    name = ' '.join(value['name'].split())[:MAX_LENGTH].strip() if isinstance(value.get('name'), str) else ''
    return {'name': name} if name else None


def listed(areas, floors):
    """Home Assistant's areas for the wizard's list, in Home Assistant's own order, each with the name of its floor."""
    names = {floor.get('floor_id'): floor.get('name') for floor in floors or [] if isinstance(floor, dict)}
    return [{'id': area['area_id'], 'name': area['name'], **({'floor': names[area['floor_id']]} if names.get(area.get('floor_id')) else {})}
            for area in areas or [] if isinstance(area, dict) and area.get('area_id') and area.get('name')]


class ScreenRooms:
    def __init__(self, path):
        self.path = path
        data = atomic.read_json(path, 1)
        rooms = data.get('rooms') if data else None
        self.rooms = {str(node): room for node, room in ((n, answer(r)) for n, r in (rooms or {}).items()) if room} \
            if isinstance(rooms, dict) else {}

    def ask(self, node, value):
        """New screen's answer for the screen it makes. No room also takes away an earlier answer for that name."""
        room = answer(value)
        if room:
            self.rooms[node] = room
            self._save()
        else:
            self.forget(node)

    def named(self, node, areas):
        """The name of the room a screen is still to get, or ''. The editor may open before Home Assistant has it."""
        room = self.rooms.get(node) or {}
        return room.get('name') or next((area.get('name') or '' for area in areas or []
                                         if isinstance(area, dict) and area.get('area_id') == room.get('id')), '') if room else ''

    def forget(self, node):
        if self.rooms.pop(node, None) is not None:
            self._save()

    async def settle(self, ha, screens, nodes, refused):
        """One look: the screens that are in Home Assistant now get their area. `screens` {node: device id}, `nodes` the
        ESPHome names that still have a profile, `refused` the error Home Assistant's own no comes as. Trouble with the
        connection goes to the caller and the answer stays for the next look; a no is said once and not asked again."""
        for node, room in list(self.rooms.items()):
            device = screens.get(node)
            if not device:
                if node not in nodes:
                    self.forget(node)   # its profile was removed before the screen ever came
                continue
            try:
                area = await self._area(ha, room)
                if area:
                    await ha.request('config/device_registry/update', device_id=device, area_id=area)
                    LOG.info('%s got its area in Home Assistant', node)
                else:
                    LOG.info('The area chosen for %s is gone from Home Assistant; it stays without one', node)
            except refused as error:
                LOG.warning('Home Assistant did not take the area of %s: %s', node, getattr(error, 'detail', '') or error)
            if self.rooms.get(node) is room:   # not an answer given again meanwhile
                self.forget(node)

    @staticmethod
    async def _area(ha, room):
        """The id of the area, made first when it is new. Read afresh: a new area may exist by now, from an earlier look
        that did not hear the answer or made by someone in Home Assistant."""
        areas = [area for area in await ha.request('config/area_registry/list') or [] if isinstance(area, dict)]
        if room.get('id'):
            return next((area['area_id'] for area in areas if area.get('area_id') == room['id']), None)
        found = next((area.get('area_id') for area in areas if same_name(area.get('name')) == same_name(room['name'])), None)
        if found:
            return found
        made = await ha.request('config/area_registry/create', name=room['name'])
        return made.get('area_id') if isinstance(made, dict) else None

    def _save(self):
        try:
            atomic.write_json(self.path, {'version': 1, 'rooms': self.rooms})
        except OSError as error:
            LOG.warning('Could not keep the rooms of new screens (%s)', type(error).__name__)
