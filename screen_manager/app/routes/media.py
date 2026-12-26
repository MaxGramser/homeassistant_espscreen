"""A player's library as the editor browses it for a favourite."""
import asyncio

from aiohttp import ClientError, web

import media_library
from i18n import t
from routes.editor import Controller


class Media(Controller):
    def routes(self):
        return [
            web.get('/api/media/browse', self.browse),
            web.get('/api/media/picture', self.picture),
            web.get('/api/media/link', self.link),
        ]

    async def browse(self, request):
        """A folder of a player's library for the editor's favourite (app 0.4.42): the top (no folder) or a folder by the
        number it was given; each item with what a favourite stores of it and a link to its prepared picture."""
        entity = request.query.get('entity', '')
        if not entity.startswith('media_player.') or entity not in self.manager.ha.states:
            raise web.HTTPNotFound()
        shelf = self.manager.shelves.setdefault('', media_library.Shelf())
        token = self.manager.media_token(request.query.get('folder') or 0)
        item = shelf.get(entity, token) if token else None
        if token and (item is None or not item['expand']):
            raise web.HTTPNotFound()
        try:
            folder = await self.manager.read_folder(entity, item)
        except (ClientError, ConnectionError, TimeoutError, OSError, ValueError) as error:
            name = self.manager.ha.states.get(entity, {}).get('attributes', {}).get('friendly_name') or entity
            return web.json_response({'error': t('addon.errors.media.browse', name=name), 'detail': type(error).__name__}, status=502)
        items = []
        for raw in folder['items']:
            number = shelf.token(entity, raw)
            items.append({'item': number, 'title': raw['title'], 'play': raw['play'], 'expand': raw['expand'], 'icon': raw['icon'],
                          'picture': f'api/media/picture?entity={entity}&item={number}' if raw['thumb'] else None,
                          'favorite': media_library.favorite_of(raw) if raw['play'] else None})
        answer = {'title': folder['title'], 'folder': token or 0, 'items': items}
        # A player that plays a Spotify link (app 0.4.84): the editor offers a field for one, knowing no brand itself.
        if not token and await self.manager.spotify_route(entity, folder) is not None:
            answer['spotify_link'] = True
        return web.json_response(answer)

    async def link(self, request):
        """A Spotify link or URI as one item of the library (app 0.4.84), in the shape media_browse gives an item: its
        title and picture from Spotify's oEmbed, its id and type as Home Assistant's media browser sends them for this
        player."""
        entity = request.query.get('entity', '')
        if not entity.startswith('media_player.') or entity not in self.manager.ha.states:
            raise web.HTTPNotFound()
        text = request.query.get('link', '')
        if media_library.spotify_short(text):
            return web.json_response({'error': t('addon.errors.media.link_short')}, status=400)
        found = media_library.spotify_link(text)
        if not found:
            return web.json_response({'error': t('addon.errors.media.link_invalid')}, status=400)
        entry = await self.manager.spotify_route(entity)
        if entry is None:
            name = self.manager.ha.states.get(entity, {}).get('attributes', {}).get('friendly_name') or entity
            return web.json_response({'error': t('addon.errors.media.link_player', name=name)}, status=400)
        kind, spotify_id = found
        title, thumb = await self.manager.spotify_card(kind, spotify_id)
        raw = media_library.spotify_item(kind, spotify_id, entry or None, title or t(f'addon.screen.media.{media_library.SPOTIFY_KINDS[kind]}'), thumb)
        number = self.manager.shelves.setdefault('', media_library.Shelf()).token(entity, raw)
        return web.json_response({'item': number, 'title': raw['title'], 'play': True, 'expand': False, 'icon': raw['icon'],
                                  'picture': f'api/media/picture?entity={entity}&item={number}' if raw['thumb'] else None,
                                  'favorite': media_library.favorite_of(raw)})

    async def picture(self, request):
        """An item's picture for the editor, prepared: an item of the library it browsed, or what a saved favourite
        plays. Never an address of the browser's choosing."""
        entity = request.query.get('entity', '')
        url = None
        token = self.manager.media_token(request.query.get('item'))
        if token:
            url = (self.manager.shelves.get('', media_library.Shelf()).get(entity, token) or {}).get('thumb')
        elif request.query.get('url'):
            wanted = request.query['url']
            saved = {((tile.get('options') or {}).get('play') or {}).get('thumb') for layout in self.manager.layouts.values()
                     for tile in layout.get('tiles', []) if tile['entity'] == entity}
            url = wanted if wanted in saved else None
        if not url:
            raise web.HTTPNotFound()
        if url not in self.manager.thumbnails:
            try:
                self.manager.thumbnails[url] = await self.manager.ha.browse_image(entity, url)
            except Exception:
                raise web.HTTPNotFound() from None
            while len(self.manager.thumbnails) > 96:
                self.manager.thumbnails.popitem(last=False)
        try:
            body = await asyncio.get_running_loop().run_in_executor(None, media_library.preview_jpeg, self.manager.thumbnails[url])
        except Exception:  # noqa: BLE001 - whatever Pillow raises for bytes that are no picture
            # Not a picture (a host's page instead of its logo, GitHub #552): no picture, and the next ask fetches again.
            self.manager.thumbnails.pop(url, None)
            raise web.HTTPNotFound() from None
        return web.Response(body=body, content_type='image/jpeg', headers={'Cache-Control': 'private, max-age=3600'})
