"""The sounds of the screens (docs/SOUNDS.md)."""
from aiohttp import web

import sounds
from i18n import t
from routes.editor import Controller


class Sounds(Controller):
    def routes(self):
        return [
            web.get('/api/sounds', self.view),
            web.post('/api/sounds', self.add),
            web.put('/api/sounds/choice', self.choose),
            web.put('/api/sounds/volume', self.volume),
            web.post('/api/sounds/test', self.test),
            web.get(r'/api/sounds/{sound:[a-z0-9-]{1,40}}.wav', self.file),
            web.delete(r'/api/sounds/{sound:[a-z0-9-]{1,40}}', self.remove),
        ]

    def error(self, error):
        return ValueError(t(f'addon.errors.sounds.{error}', seconds=f'{sounds.MAX_SECONDS:g}', most=sounds.MAX_OWN))

    async def view(self, request):
        """Events (Calls, Doorbell, Alerts): every sound, and per kind the one for every screen and each screen's own."""
        return web.json_response(self.manager.sounds.view(self.manager.sound_screens()))

    async def file(self, request):
        """A sound as the screens get it, for the editor to play."""
        volume = request.query.get('volume')
        try:
            volume = int(volume) if volume not in (None, '') else None
        except ValueError:
            volume = None
        data = self.manager.sounds.wav(request.match_info['sound'], volume)
        if data is None:
            raise web.HTTPNotFound()
        return web.Response(body=data, content_type='audio/wav', headers={'Cache-Control': 'no-cache'})

    async def add(self, request):
        """A sound someone cut in the editor, as a WAV of 16 kHz mono (sounds.checked). Read in parts against the longest
        sound (sounds.MOST_BYTES), past the app's limit for a request (128 KB): five seconds are 160 KB."""
        data = bytearray()
        async for part in request.content.iter_chunked(64 * 1024):
            data += part
            if len(data) > sounds.MOST_BYTES:
                raise self.error('long')
        try:
            sound = self.manager.sounds.add(request.query.get('name', ''), data)
        except ValueError as error:
            raise self.error(str(error)) from None
        return web.json_response({'id': sound, **self.manager.sounds.view(self.manager.sound_screens())})

    async def remove(self, request):
        try:
            self.manager.sounds.remove(request.match_info['sound'])
        except ValueError as error:
            raise self.error(str(error)) from None
        return web.json_response(self.manager.sounds.view(self.manager.sound_screens()))

    async def volume(self, request):
        """How loud the screens play a kind of sound, in dB of full scale (sounds.VOLUME_RANGE)."""
        body = await request.json()
        try:
            self.manager.sounds.set_volume(str((body or {}).get('kind') or ''), (body or {}).get('volume'))
        except (ValueError, AttributeError):
            raise self.error('volume') from None
        return web.json_response(self.manager.sounds.view(self.manager.sound_screens()))

    async def test(self, request):
        """The Test key of a screen: it plays its sound of a kind as it would for real (manager.sound_test)."""
        body = await request.json()
        body = body if isinstance(body, dict) else {}
        try:
            await self.manager.sound_test(str(body.get('kind') or ''), str(body.get('screen') or ''))
        except ValueError as error:
            raise self.error(str(error)) from None
        return web.json_response({'ok': True})

    async def choose(self, request):
        """The sound of a kind for every screen (`screen` empty) or for one ('' follows every screen's)."""
        body = await request.json()
        if not isinstance(body, dict):
            raise self.error('unknown')
        try:
            self.manager.sounds.choose(str(body.get('kind') or ''), str(body.get('screen') or ''), str(body.get('sound') or ''))
        except ValueError as error:
            raise self.error(str(error)) from None
        return web.json_response(self.manager.sounds.view(self.manager.sound_screens()))
