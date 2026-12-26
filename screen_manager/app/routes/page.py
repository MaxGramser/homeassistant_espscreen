"""The editor's page: the Vite build of web/, its assets, and the service worker of its own."""
from aiohttp import web

from routes.editor import Controller

# The editor's own service worker (Page.own_worker): it takes the page from Home Assistant's at once and answers
# nothing, so no worker stands between the editor and its requests.
OWN_WORKER = ("self.addEventListener('install', () => self.skipWaiting());\n"
              "self.addEventListener('activate', (event) => event.waitUntil(self.clients.claim()));\n")


class Page(Controller):
    def __init__(self, editor):
        super().__init__(editor)
        self.html = (editor.static / 'index.html').read_text()

    def routes(self):
        return [
            web.get('/', self.index),
            web.get('/sw.js', self.own_worker),
        ]

    async def index(self, request):
        # SCREEN_DEV reads the file every time, so a fresh `npm run build` shows up without a restart.
        return web.Response(text=(self.editor.static / 'index.html').read_text() if self.editor.development else self.html, content_type='text/html')

    # A service worker of the editor's own, for the app's own address alone (web/src/own-worker.ts). Home Assistant's
    # worker, at the root of its site, otherwise stands between the editor and every request it makes, and Safari does
    # not end a request that goes through a worker when the page gives it up: the connection stays taken until the app
    # answers, or for good on one that died while the Mac slept. Six of them and nothing of Home Assistant loads any more
    # (measured in WebKit, 2026-12-17). The narrowest worker is the one that serves a page, and this one answers nothing
    # itself (it has no fetch handler), so the editor's requests go to the network as they would without any worker.
    async def own_worker(self, request):
        return web.Response(text=OWN_WORKER, content_type='text/javascript')


async def keep_assets(request, response):
    """The built script, styles and fonts under /assets/ never change under their name (Vite names each file after a
    hash of its content), so a browser keeps them instead of fetching about 310 KB on every open (app 0.2.78).
    `private`: behind ingress the request carries Home Assistant's session. index.html and api/ stay no-store."""
    if request.path.startswith('/assets/') and response.status in (200, 304):
        response.headers['Cache-Control'] = 'private, max-age=31536000, immutable'
    # A plugin's picture is asked for under its commit (plugins.image_url), so it too can be kept: a day.
    elif request.path.startswith('/api/plugins/') and request.path.endswith('/image') and response.status == 200:
        response.headers['Cache-Control'] = 'private, max-age=86400'
    # A plugin's module for the preview is asked for under its version and the preview's number
    # (plugins.modules_on), so a browser keeps it as well and the app hands it out once.
    elif request.path.startswith('/api/plugins/') and request.path.endswith('/module') and response.status == 200:
        response.headers['Cache-Control'] = 'private, max-age=86400'
    # So is a picture of its README asked for under the commit (`v`); a folder's has none and is asked for again.
    elif request.path.startswith('/api/plugins/') and '/readme/' in request.path and request.query.get('v') \
            and response.status == 200:
        response.headers['Cache-Control'] = 'private, max-age=86400'
