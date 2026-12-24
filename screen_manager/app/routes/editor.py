"""What every controller of the editor's API shares: the editor it answers, and the shape of a controller."""
import json
import secrets

from aiohttp import web

import core
from editor_files import EDITOR_BUNDLE, STATIC, editor_bundle


class Editor:
    """The editor this app serves: the manager behind it, the token of its page, and what it may offer."""

    def __init__(self, manager, development=False):
        self.manager, self.development, self.static = manager, development, STATIC
        self.csrf = secrets.token_urlsafe(32)
        # Named editor features. An experiment can sit behind SCREEN_EDITOR_ENV=development here and never changes
        # authentication or firmware capabilities; taller tiles left that stage in 0.3.1.
        # Plugins (docs/PLUGINS.md), on in every app since 0.4.87 (core.plugins_enabled).
        self.features = {'tall_tiles': True, 'plugins': core.plugins_enabled()}

    def bundle(self):
        """The editor's script the page gets: read again with the page under SCREEN_DEV, so the live answer and the page
        never name two (a page that runs another reloads itself, web/src/stores/editor-version.ts)."""
        return editor_bundle(self.static) if self.development else EDITOR_BUNDLE


class Controller:
    """The addresses of one subject: a method per address, and `routes` as the table that says which is which. A subject
    that runs something of its own starts it in `start` and ends it in `stop`."""

    def __init__(self, editor):
        self.editor, self.manager = editor, editor.manager

    def routes(self):
        return []

    async def start(self, app):
        """The app starts to answer."""

    async def stop(self, app):
        """The app stops."""


async def in_parts(request, most):
    """A request's JSON, read in parts past the app's limit for a request (128 KB)."""
    data = bytearray()
    async for part in request.content.iter_chunked(64 * 1024):
        data += part
        if len(data) > most:
            raise web.HTTPRequestEntityTooLarge(max_size=most, actual_size=len(data))
    return json.loads(data)
