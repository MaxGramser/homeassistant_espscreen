"""A floor plan of one's own under a robot (vacuum_picture.py, docs/MAP.md)."""
import asyncio
import functools

from aiohttp import web

import vacuum_picture
from i18n import t
from routes.editor import Controller


class VacuumMaps(Controller):
    def routes(self):
        return [
            web.get('/api/vacuum-map/{entity}', self.view),
            web.post('/api/vacuum-map/{entity}', self.add),
            web.put('/api/vacuum-map/{entity}', self.place),
            web.delete('/api/vacuum-map/{entity}', self.remove),
            web.get('/api/vacuum-map/{entity}/template', self.template),
            web.get('/api/vacuum-map/{entity}/picture', self.file),
        ]

    # ----- A floor plan of one's own under a robot (vacuum_picture.py, docs/VACUUM.md "A map of your own") -----
    def robot(self, request):
        entity = request.match_info['entity']
        if not vacuum_picture.ENTITY.fullmatch(entity) or entity not in self.manager.ha.states:
            raise web.HTTPNotFound()
        return entity

    def answer(self, entity):
        own, there = self.manager.own_maps.of(entity), self.manager.ha.states
        name = lambda eid: ((there.get(eid) or {}).get('attributes') or {}).get('friendly_name') or eid.split('.', 1)[1]
        floor = self.manager.robot_map(entity)
        return web.json_response({'robot': name(entity), 'map': name(floor) if floor and self.manager.robot_maps(entity) > 1 else None,
                                  'screens': self.manager.robot_screens(entity), 'own': {key: own[key] for key in ('digest', 'width', 'height', 'fit')} | {'view': own['frame']['view']} if own else None,
                                  'live': self.manager.robots.follows(entity), 'frame': list(vacuum_picture.FRAME)})

    def changed(self, entity):
        self.manager.ha.dirty.add(entity)
        self.manager.ha.changed.set()
        self.manager.ha.state_events.notify(entity)  # the editor's own drawing of the tile
        return self.answer(entity)

    async def view(self, request):
        return self.answer(self.robot(request))

    async def template(self, request):
        """The robot's map to draw over, without the robot, as a picture of three to two."""
        entity = self.robot(request)
        held = await self.manager.robot_drawing(entity)
        if not held:
            raise web.HTTPNotFound(text=t('addon.errors.map_picture_none'))
        # Only one that is saved is drawn over: to look at it does not move where the picture that comes back lies.
        saved = request.query.get('save') == '1'
        make = functools.partial(self.manager.own_maps.handed_out, entity, held[2]) if saved else functools.partial(vacuum_picture.template, held[2])
        data = await asyncio.get_running_loop().run_in_executor(None, make)
        headers = {'Cache-Control': 'no-store'}
        if saved:
            headers['Content-Disposition'] = f'attachment; filename="{entity.split(".")[1]}-map.png"'
        return web.Response(body=data, content_type='image/png', headers=headers)

    async def file(self, request):
        data = self.manager.own_maps.raw(self.robot(request))
        if data is None:
            raise web.HTTPNotFound()
        return web.Response(body=data, content_type='image/png', headers={'Cache-Control': 'no-store'})

    async def add(self, request):
        entity = self.robot(request)
        data = bytearray()
        async for part in request.content.iter_chunked(64 * 1024):
            data += part
            if len(data) > vacuum_picture.MOST_BYTES:
                raise web.HTTPRequestEntityTooLarge(max_size=vacuum_picture.MOST_BYTES, actual_size=len(data))
        held = await self.manager.robot_drawing(entity)
        if not held:
            raise web.HTTPNotFound(text=t('addon.errors.map_picture_none'))
        try:
            await asyncio.get_running_loop().run_in_executor(None, self.manager.own_maps.add, entity, data, held[2])
        except ValueError:
            raise web.HTTPBadRequest(text=t('addon.errors.button_image')) from None
        self.manager.robots.start(entity)  # laid on the robot's own measure as soon as it says where it is
        return self.changed(entity)

    async def place(self, request):
        entity = self.robot(request)
        try:
            self.manager.own_maps.place(entity, (await request.json()).get('fit'))
        except (ValueError, AttributeError):
            raise web.HTTPBadRequest(text=t('addon.errors.pages.fields')) from None
        return self.changed(entity)

    async def remove(self, request):
        entity = self.robot(request)
        self.manager.own_maps.remove(entity)
        return self.changed(entity)
