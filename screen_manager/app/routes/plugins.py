"""The Plugins page: what there is, what a screen runs, and what a plugin is asked (docs/PLUGINS.md)."""
import asyncio
import contextlib

from aiohttp import web

import entity_settings
from i18n import REQUEST_LANGUAGE, shown, t
from routes.editor import Controller


class Plugins(Controller):
    def routes(self):
        return [
            web.get('/api/plugins', self.view),
            web.post('/api/screens/{inbox}/plugins', self.apply),
            web.post('/api/screens/{inbox}/plugins/suggested', self.answer_suggested),
            web.get('/api/boards/{board}/plugins/suggested', self.suggested_for_board),
            web.get('/api/screens/{inbox}/plugins/file', self.file),
            web.put('/api/plugins/{plugin}/secrets/{input}', self.secret),
            web.post('/api/plugins/{plugin}/choices/{fetch}', self.choices),
            web.post('/api/screens/{inbox}/plugins/plan', self.plan),
            web.put('/api/plugins/{plugin}/like', self.like),
            web.put('/api/plugins/{plugin}/rating', self.rate),
            web.post('/api/plugins/{plugin}/ask', self.ask),
            web.put('/api/plugins/counting', self.counting),
            web.get('/api/plugins/{plugin}/image', self.image),
            web.get('/api/plugins/{plugin}/shots/{file}', self.shot),
            web.get('/api/plugins/modules', self.modules),
            web.get('/api/plugins/{plugin}/module', self.module),
            web.get('/api/plugins/drawings', self.drawings),
            web.post('/api/plugins/{plugin}/draw', self.draw),
            web.get('/api/plugins/{plugin}/readme/{path:.+}', self.readme_image),
            web.post('/api/plugins/link', self.link),
            web.delete('/api/plugins/{plugin}/link', self.forget),
            web.delete('/api/plugins/{plugin}/folder', self.forget_folder),
            web.get('/api/screens/{inbox}/plugins/settings', self.settings),
            web.get('/api/screens/{inbox}/plugins/settings/events', self.settings_events),
            web.post('/api/screens/{inbox}/plugins/settings', self.set_setting),
        ]

    async def start(self, app):
        plugins = self.manager.plugins
        plugins.counting_task = asyncio.create_task(plugins.counting())
        # A plugin build the app restarted during starts once more by itself (Plugins.settle, docs/BUILDS.md).
        plugins.resume_task = asyncio.create_task(plugins.resume_after_start())

    async def stop(self, app):
        for name in ('counting_task', 'resume_task'):
            task = getattr(self.manager.plugins, name, None)
            if task and not task.done():
                task.cancel()
                with contextlib.suppress(asyncio.CancelledError):
                    await task

    async def view(self, request):
        await self.manager.plugins.refresh_index(force=request.query.get('refresh') == '1')
        await self.manager.plugins.refresh_links(force=request.query.get('refresh') == '1')
        await self.manager.plugins.refresh_likes()
        await self.manager.plugins.refresh_shots()
        await self.manager.plugins.refresh_reasons()
        return web.json_response(self.manager.plugins.payload(REQUEST_LANGUAGE.get()))

    async def answer_suggested(self, request):
        """The card above a screen that suggests a plugin for its board's hardware: {"plugin": id, "yes": bool}."""
        data = await request.json()
        if not isinstance(data, dict) or not isinstance(data.get('plugin'), str) or type(data.get('yes')) is not bool:
            raise ValueError(t('addon.errors.plugins.request'))
        result = await self.manager.plugins.answer_suggestion(request.match_info['inbox'], data['plugin'], data['yes'])
        self.manager.notify()
        return web.json_response(result)

    async def suggested_for_board(self, request):
        """New screen's Plugins step: what is suggested for the board chosen in its first step."""
        return web.json_response({'plugins': self.manager.plugins.suggest_for_board(request.match_info['board'])})

    async def apply(self, request):
        result = await self.manager.plugins.apply(request.match_info['inbox'], await request.json())
        self.manager.notify()
        return web.json_response(result)

    async def file(self, request):
        return web.json_response(self.manager.plugins.file_for(request.match_info['inbox']))

    async def secret(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        return web.json_response(self.manager.plugins.set_secret(request.match_info['plugin'], request.match_info['input'],
                                                                 data.get('value')))

    # The tile's options as they are kept (plugin API 0.12: typed, a list as a list), in a body so no type is lost on
    # the way; `screen`: the screen the inspector shows, whose own plugin of that id answers; `search`: what the
    # person typed in a searched list.
    async def asked(self, request):
        data = await request.json()
        if not isinstance(data, dict) or not isinstance(data.get('options', {}), dict):
            raise ValueError(t('addon.errors.plugins.request'))
        screen = data.get('screen')
        return data.get('options') or {}, screen if isinstance(screen, str) and screen else None, data

    async def choices(self, request):
        options, screen, data = await self.asked(request)
        return web.json_response(await self.manager.plugins.choices(request.match_info['plugin'], request.match_info['fetch'],
                                                                    options, screen, data.get('search') or ''))

    async def plan(self, request):
        return web.json_response(self.manager.plugins.plan(request.match_info['inbox'], await request.json(),
                                                           REQUEST_LANGUAGE.get()))

    async def like(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        return web.json_response(await self.manager.plugins.like(request.match_info['plugin'], data.get('like') is True,
                                                                 data.get('consent') is True))

    # Stars for a plugin a screen runs, the stars card's Later and Never, and counting (plugin_likes.py).
    async def rate(self, request):
        data = await request.json()
        stars = data.get('stars') if isinstance(data, dict) else 'no'
        if not (stars is None or (isinstance(stars, int) and not isinstance(stars, bool) and 1 <= stars <= 5)):
            raise ValueError(t('addon.errors.plugins.request'))
        screen = data.get('screen') if isinstance(data.get('screen'), str) else None
        result = await self.manager.plugins.rate(request.match_info['plugin'], stars, screen)
        self.manager.notify()
        return web.json_response(result)

    async def ask(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        result = self.manager.plugins.card_answer(request.match_info['plugin'], data.get('action'))
        self.manager.notify()
        return web.json_response({'likes': result})

    async def counting(self, request):
        data = await request.json()
        if not isinstance(data, dict) or not isinstance(data.get('on'), bool):
            raise ValueError(t('addon.errors.plugins.request'))
        result = await self.manager.plugins.set_counting(data['on'])
        self.manager.notify()
        return web.json_response({'likes': result})

    async def image(self, request):
        # A plugin's picture for the Plugins page (store.png), served by the app: the editor shows no picture of
        # another address (its img-src is 'self').
        body = await self.manager.plugins.store_image(request.match_info['plugin'])
        if body is None:
            raise web.HTTPNotFound()
        return web.Response(body=body, content_type='image/png')

    async def shot(self, request):
        # One of a plugin's pictures in the store (plugins/shots.py); its address names its bytes, so a browser keeps it.
        body = await self.manager.plugins.shot(request.match_info['plugin'], request.match_info['file'])
        if body is None:
            raise web.HTTPNotFound()
        return web.Response(body=body, content_type='image/webp', headers={'Cache-Control': 'private, max-age=31536000, immutable'})

    async def modules(self, request):
        # The plugins of a screen whose own code the preview of this number can load (plugin_module.py).
        return web.json_response(await self.manager.plugins.modules_on(request.query.get('screen'), request.query.get('abi')))

    async def module(self, request):
        body = await self.manager.plugins.module(request.match_info['plugin'], request.query.get('abi'), request.query.get('screen'))
        if body is None:
            raise web.HTTPNotFound()
        return web.Response(body=body, content_type='application/wasm')

    async def drawings(self, request):
        # The plugins of a screen whose code the preview does not have, and what the editor can do about it (plugins/drawing.py).
        found = await self.manager.plugins.drawings_on(request.query.get('screen'), request.query.get('abi'))
        return web.json_response({plugin: {**about, 'reason': shown(about.get('reason'))} for plugin, about in found.items()})

    async def draw(self, request):
        """A person asks for a plugin's drawing: {"screen": inbox, "abi": the preview's number}. The build of the line that
        makes it, or null when there is one already."""
        data = await request.json()
        if not isinstance(data, dict) or not isinstance(data.get('screen'), str) or not isinstance(data.get('abi'), str):
            raise ValueError(t('addon.errors.plugins.request'))
        build = await self.manager.plugins.draw(request.match_info['plugin'], data['screen'], data['abi'])
        return web.json_response({'build': self.manager.build_queue.view(build) if build else None})

    async def readme_image(self, request):
        # A picture of a plugin's README (a relative path in it), served by the app for the same reason as store.png.
        found = await self.manager.plugins.readme_image(request.match_info['plugin'], request.match_info['path'])
        if found is None:
            raise web.HTTPNotFound()
        body, media = found
        return web.Response(body=body, content_type=media)

    async def link(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        entry = await self.manager.plugins.resolve_link(data.get('url'), data.get('branch'), data.get('folder'))
        return web.json_response(self.manager.plugins.editor_plugin(entry, REQUEST_LANGUAGE.get()))

    async def forget(self, request):
        self.manager.plugins.forget_link(request.match_info['plugin'])
        return web.json_response({'ok': True})

    async def forget_folder(self, request):
        # A plugin someone was making, off the Plugins page: its folder goes to tessera-plugins/.removed/.
        moved = self.manager.plugins.forget_folder(request.match_info['plugin'])
        return web.json_response({'ok': True, 'moved_to': str(moved)})

    async def settings(self, request):
        return web.json_response(self.manager.plugins.settings_for(request.match_info['inbox'], REQUEST_LANGUAGE.get()))

    async def settings_events(self, request):
        language = REQUEST_LANGUAGE.get()
        return await entity_settings.stream(self.manager, request,
            lambda: self.manager.plugins.settings_for(request.match_info['inbox'], language))

    async def set_setting(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        result = await self.manager.plugins.set_setting(request.match_info['inbox'], data.get('entity'), data.get('value'))
        return web.json_response(result)
