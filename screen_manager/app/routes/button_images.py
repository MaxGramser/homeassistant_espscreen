"""The photos on buttons (docs/BUTTON.md, "A picture")."""
import io

from aiohttp import web

import button_images
from i18n import t
from routes.editor import Controller


class ButtonImages(Controller):
    def routes(self):
        return [
            web.get('/api/button-images', self.view),
            web.post('/api/button-images', self.add),
            web.get('/api/button-images/{image}', self.file),
            web.delete('/api/button-images/{image}', self.remove),
        ]

    async def view(self, request):
        """The photos kept for buttons (button_images.py): id, size and how far each is darkened for white words."""
        return web.json_response({'images': self.manager.button_images.list()})

    async def add(self, request):
        """A photo for a button from the editor, read in parts past the app's limit for a request (128 KB)."""
        data = bytearray()
        async for part in request.content.iter_chunked(64 * 1024):
            data += part
            if len(data) > button_images.MOST_BYTES:
                raise web.HTTPRequestEntityTooLarge(max_size=button_images.MOST_BYTES, actual_size=len(data))
        try:
            image = self.manager.button_images.add(data)
        except ValueError:
            raise web.HTTPBadRequest(text=t('addon.errors.button_image')) from None
        return web.json_response({'id': image, 'images': self.manager.button_images.list()})

    async def file(self, request):
        """A kept photo as it is, or (`?w=&h=&align=`) as a screen gets it for a key's face of that size: the editor's
        mockup and its choices."""
        image = request.match_info['image']
        try:
            width, height = int(request.query.get('w', 0)), int(request.query.get('h', 0))
        except ValueError:
            width = height = 0
        if 0 < width <= 2048 and 0 < height <= 2048:
            # As a screen gets it for a key's face of that size, its words' place darkened (button_images.for_place).
            placed = self.manager.button_images.for_place(image, width, height, request.query.get('align', 'center'))
            if placed is None:
                raise web.HTTPNotFound()
            out = io.BytesIO()
            placed.save(out, 'JPEG', quality=85)
            data = out.getvalue()
        else:
            data = self.manager.button_images.raw(image)
        if data is None:
            raise web.HTTPNotFound()
        return web.Response(body=data, content_type='image/jpeg', headers={'Cache-Control': 'max-age=31536000, immutable'})

    async def remove(self, request):
        try:
            self.manager.button_images.remove(request.match_info['image'])
        except ValueError:
            raise web.HTTPBadRequest(text=t('addon.errors.button_image')) from None
        return web.json_response({'images': self.manager.button_images.list()})
