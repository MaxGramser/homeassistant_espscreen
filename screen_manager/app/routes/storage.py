"""The SD card of a screen (docs/STORAGE.md). File names go in bodies, never in an address."""
from aiohttp import web

import storage
from i18n import t
from routes.editor import Controller

# The reasons a job of an SD card may fail (storage.Fault), each with a sentence (addon.errors.storage).
STORAGE_FAULTS = ('offline', 'layout', 'gone', 'missing', 'full', 'exists', 'changed', 'broken', 'card', 'large', 'unreadable', 'busy', 'enough', 'lost', 'unknown')


def fault_words(why):
    return t(f'addon.errors.storage.{why if why in STORAGE_FAULTS else "card"}')


class Storage(Controller):
    def routes(self):
        return [
            web.get('/api/screens/{inbox}/storage', self.overview),
            web.get('/api/screens/{inbox}/storage/photos', self.photos),
            web.post('/api/screens/{inbox}/storage/files', self.files),
            web.post('/api/screens/{inbox}/storage/count', self.count),
            web.get('/api/screens/{inbox}/storage/{size:small|large}/{key:[0-9a-f]{20}}', self.picture),
            web.post('/api/screens/{inbox}/storage/delete', self.delete),
            web.post('/api/screens/{inbox}/storage/look', self.look),
            web.post('/api/screens/{inbox}/storage/uploads', self.upload),
            web.post('/api/screens/{inbox}/storage/uploads/watch', self.watch),
            web.put('/api/screens/{inbox}/storage/uploads/{upload:[0-9a-f]{12}}', self.piece),
            web.delete('/api/screens/{inbox}/storage/uploads/{upload:[0-9a-f]{12}}', self.cancel),
        ]

    async def asked(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        return self.manager.storage_screen(request.match_info['inbox']), data

    async def overview(self, request):
        return web.json_response(await self.manager.storage.overview(self.manager.storage_screen(request.match_info['inbox'])))

    async def photos(self, request):
        return web.json_response({'photos': await self.manager.storage.photos(self.manager.storage_screen(request.match_info['inbox']))})

    async def files(self, request):
        inbox, data = await self.asked(request)
        return web.json_response(await self.manager.storage.files(inbox, str(data.get('key') or ''), str(data.get('plugin') or '')))

    async def count(self, request):
        inbox, data = await self.asked(request)
        return web.json_response(await self.manager.storage.count_of(inbox, str(data.get('key') or '')))

    async def picture(self, request):
        inbox, large = self.manager.storage_screen(request.match_info['inbox']), request.match_info['size'] == 'large'
        picture = await (self.manager.storage.large if large else self.manager.storage.small)(inbox, request.match_info['key'])
        if picture is None:
            raise web.HTTPNotFound()
        return web.Response(body=picture, content_type='image/jpeg')

    async def delete(self, request):
        inbox, data = await self.asked(request)
        keys = data.get('keys')
        if not isinstance(keys, list) or not all(isinstance(key, str) for key in keys) or not keys:
            raise ValueError(t('addon.errors.invalid_input'))
        done = await self.manager.storage.delete(inbox, keys)
        return web.json_response({'deleted': done['deleted'], 'failed': [{'key': key, 'why': why, 'error': fault_words(why)} for key, why in done['failed']]})

    async def look(self, request):
        """A person has the tab open: the screen looks at its slot often, and says now what is in it."""
        inbox = self.manager.storage_screen(request.match_info['inbox'])
        await self.manager.storage.knock(inbox)
        if self.manager.sent.get(inbox):
            await self.manager.ping(inbox, self.manager.screen(inbox))
        return web.json_response({'storage': self.manager.storage_view(self.manager.screen(inbox))})

    def upload_view(self, view):
        return {**view, 'error': fault_words(view['why']) if view['why'] else ''}

    async def upload(self, request):
        # Also while the screen is away: its file waits here for it, and the page for the files after it.
        data = await request.json()
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        if self.manager.screen(inbox) is None or not (self.manager.storage_view(self.manager.screen(inbox)) or {}).get('ready'):
            raise ValueError(t('addon.errors.not_paired'))
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        view = self.manager.storage.start(inbox, data.get('name'), data.get('size'), data.get('album') is not False, str(data.get('key') or ''))
        return web.json_response(self.upload_view(view))

    async def piece(self, request):
        """A piece of a file, read past the app's limit for a request (128 KB): at most storage.MAX_PIECE."""
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        piece = bytearray()
        async for part in request.content.iter_chunked(64 * 1024):
            piece += part
            if len(piece) > storage.MAX_PIECE:
                raise storage.Fault('large')
        try:
            at = int(request.query.get('at', '0'))
        except ValueError:
            at = -1
        if at < 0:
            raise ValueError(t('addon.errors.invalid_input'))
        return web.json_response(self.upload_view(self.manager.storage.piece(inbox, request.match_info['upload'], at, bytes(piece))))

    async def watch(self, request):
        data = await request.json()
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        uploads = data.get('uploads') if isinstance(data, dict) else None
        if not isinstance(uploads, list) or len(uploads) > 50 or not all(isinstance(one, str) for one in uploads):
            raise ValueError(t('addon.errors.invalid_input'))
        return web.json_response({'uploads': [self.upload_view(view) for view in self.manager.storage.watch(inbox, uploads)]})

    async def cancel(self, request):
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        self.manager.storage.cancel(inbox, request.match_info['upload'])
        return web.json_response({})
