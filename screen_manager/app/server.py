"""HA Ingress app. HA writes: text.set_value on discovered inboxes (or the screen_message action on firmware 0.2.33+), each
screen's alert actions when an alert event for every screen fires, and one persistent notification when a nightly update
stops.

This file starts it all: the app's own API for the editor (routes/, a controller per subject), the camera port, Home
Assistant (home_assistant/) and the manager between it and the screens (manager/, a trait per subject)."""
import asyncio
import contextlib
import logging
import os
from pathlib import Path

from aiohttp import ClientSession, ClientTimeout, web

import app_memory
import core
import loop_watch
import mcp_server
import picture_links
import quiet_logs
import storage
from home_assistant import HomeAssistant, Refused
from i18n import REQUEST_LANGUAGE, TRANSLATIONS, t
from layout_store import Conflict
from manager import Manager
from mcp_server import everything
from routes import controllers
from routes.editor import Editor
from routes.page import keep_assets
from routes.storage import fault_words

LOG = logging.getLogger('screen_manager')


@web.middleware
class Guard:
    """In front of every address: who may ask, and what an error says to the page."""

    def __init__(self, editor):
        self.editor, self.said = editor, set()

    def undrawn(self, request, why):
        """A layout the editor's preview does not get: its tiles stay undrawn, and it asks again every ten seconds. Each reason
        once in the log, or a home where it happens shows nothing at all (a tester on dev, 2026-12-16)."""
        if request.path not in {'/api/firmware-preview', '/api/firmware-preview/draw'} or why in self.said:
            return
        if len(self.said) >= 50:
            self.said.clear()
        self.said.add(why)
        LOG.warning('The editor cannot draw its tiles: %s', why)

    async def __call__(self, request, handler):
        # The editor's language for the messages this request answers with (app 0.2.90). An EventSource sends no headers of
        # its own, so the live updates (/api/events) carry it in the address.
        REQUEST_LANGUAGE.set(TRANSLATIONS.resolve(request.headers.get('X-ESP-Screens-Language') or request.query.get('language') or 'en'))
        # Docker's health check asks the app itself whether it is up, from inside the container (issue #23). It is the
        # one address the app answers besides Home Assistant's, it says nothing but "ok", and it changes nothing.
        if request.path == '/health' and request.method in {'GET', 'HEAD'}:
            return web.Response(text='ok\n', content_type='text/plain', headers={'Cache-Control': 'no-store'})
        allowed = {'127.0.0.1', '::1'} if self.editor.development else {'172.30.32.2'}
        if request.remote not in allowed:
            raise web.HTTPForbidden(text=t('addon.errors.open_through_ha'))
        if request.method not in {'GET', 'HEAD'} and request.headers.get('X-Screen-CSRF') != self.editor.csrf:
            self.undrawn(request, 'the page is from before the app started, reload it')
            raise web.HTTPForbidden(text=t('addon.errors.refresh_page'))
        self.editor.manager.ahead.touch()  # somebody is here: nothing is drawn ahead meanwhile
        try:
            response = await handler(request)
        except Conflict as error:
            return web.json_response({'error': str(error), 'conflict': True}, status=409)
        except storage.Fault as error:
            return web.json_response({'error': fault_words(error.why), 'why': error.why}, status=409)
        except ValueError as error:
            self.undrawn(request, str(error))
            return web.json_response({'error': str(error)}, status=400)
        # Home Assistant said no, or can't be reached (Identify, Try it, a setting): a sentence the page shows, never a
        # bare 500 with a traceback in the log (app 0.2.78). Refused is a ConnectionError, so it comes first.
        except Refused as error:
            return web.json_response({'error': t('addon.errors.ha_refused', reason=error.detail or t('addon.errors.no_reason'))}, status=400)
        except (ConnectionError, TimeoutError) as error:
            self.undrawn(request, f'Home Assistant does not answer ({type(error).__name__})')
            return web.json_response({'error': t('addon.errors.ha_unreachable')}, status=503)
        except web.HTTPRequestEntityTooLarge:
            self.undrawn(request, 'the layout is larger than the app takes')
            return web.json_response({'error': t('addon.errors.too_large')}, status=413)
        except (TypeError, KeyError) as error:
            # Input the handler could not read, or a slip of the app's own that looks just like it: the page gets the
            # one sentence either way, and the log the traceback, so a bug is not taken for bad input.
            LOG.warning('%s %s: %s (%s)', request.method, request.path, type(error).__name__, error, exc_info=True)
            return web.json_response({'error': t('addon.errors.invalid_input')}, status=400)
        if response.prepared:
            return response  # streamed (SSE) responses set their headers before prepare()
        response.headers['Cache-Control'] = 'no-store'
        response.headers['X-Content-Type-Options'] = 'nosniff'
        # The LVGL preview compiles the bundled WASM module. Allow that narrowly;
        # JavaScript eval and inline scripts remain disallowed.
        response.headers['Content-Security-Policy'] = "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self'; img-src 'self' data:; connect-src 'self'; base-uri 'none'; form-action 'self'"
        return response


def create_app(manager, development=False):
    """The editor's API with its page: every controller's addresses, behind the guard."""
    editor = Editor(manager, development)
    # A layout of 48 tiles with actions on their taps passes 16 KB, the limit from the twenty-tile days; the largest the
    # rules allow stays under about 75 KB (app 0.2.78). The YAML override keeps its own 12 KB limit (firmware/sidecars.py).
    app = web.Application(middlewares=[Guard(editor)], client_max_size=128 * 1024)
    app.on_response_prepare.append(keep_assets)

    async def stop(app):
        await manager.close()
    app.on_cleanup.append(stop)
    for controller in controllers(editor):
        app.router.add_routes(controller.routes())
        app.on_startup.append(controller.start)
        app.on_cleanup.append(controller.stop)
    app.router.add_static('/assets/', editor.static / 'assets')
    return app


async def addon_self(session):
    """This app's slug and version from the Supervisor (/addons/self/info, which needs no role), (None, None) without a
    Supervisor."""
    token = os.environ.get('SUPERVISOR_TOKEN', '')
    if not token:
        return None, None
    try:
        async with session.get('http://supervisor/addons/self/info', headers={'Authorization': f'Bearer {token}'},
                               timeout=ClientTimeout(total=10)) as response:
            info = await response.json()
        data = info.get('data') or {}
        slug, version = data.get('slug'), data.get('version')
        return (slug if isinstance(slug, str) else None), (version if isinstance(version, str) else None)
    except Exception as error:
        LOG.info('Reading the app slug failed (%s)', type(error).__name__)
        return None, None


async def main():
    development = os.environ.get('SCREEN_DEV') == '1'
    token = os.environ.get('SUPERVISOR_TOKEN', '')
    if development and os.environ.get('HA_TOKEN_FILE'):
        token = Path(os.environ['HA_TOKEN_FILE']).read_text().strip()
    if not token:
        raise SystemExit('No Home Assistant access. Start the app via Supervisor.')
    async with ClientSession(timeout=ClientTimeout(total=20)) as session:
        # The branch the screens build from (docs/RELEASING.md, "Testing dev"): dev for an app added from the `#dev` URL,
        # or for the image GitHub builds from dev (docs/DOCKER.md, "Testing dev").
        slug, version = await addon_self(session)
        core.set_channel(core.start_channel(slug))
        core.set_version(version)
        LOG.info('App %s %s, channel %s, screens build from %s', slug or 'without a Supervisor', version or '',
                 core.channel() or 'none', core.ref() if core.channel() else 'the ref they have')
        ha = HomeAssistant(session, os.environ.get('HA_API', 'http://supervisor/core/api'), token)
        manager = Manager(ha, Path(os.environ.get('SCREEN_DATA', '/data')) / 'screens.json')
        # Every screen's YAML on what this app builds from, before anything can build it (core.ref): after an update of
        # the app its screens build its new release, whoever starts the build.
        moved = manager.firmware.follow_release()
        if moved:
            LOG.info('Screens now build from %s: %s', core.ref(), ', '.join(moved))
        # handle_signals: SIGTERM (the Supervisor stopping the app, `docker stop`) and SIGINT end the app through the
        # cleanup below, which also stops a running build, instead of waiting ten seconds for SIGKILL (app 0.2.78).
        runner = web.AppRunner(create_app(manager, development), access_log=None, handle_signals=True)
        await runner.setup()
        await web.TCPSite(runner, '127.0.0.1' if development else '0.0.0.0', 8099).start()
        # Camera images for the screens: their own port on the LAN, not the ingress page (docs/CAMERA.md).
        cameras = web.AppRunner(picture_links.web_app(manager.links, manager.live, manager.talks, manager.files, manager.storage, manager.zoom), access_log=None)
        await cameras.setup()
        # A port another program holds turns camera images off, and nothing else.
        await picture_links.open_port(cameras)
        # What an AI connected to Home Assistant may read and change of the screens, on the Supervisor's own network
        # (docs/MCP.md).
        door = mcp_server.Door(ha, session, lambda: everything.tools(manager, manager.path.parent), everything.INTRODUCTION, manager.path.parent, version)
        try:
            await asyncio.gather(ha.run(), loop_watch.LoopWatch().run(), door.run(), *manager.loops())
        finally:
            await door.close()
            await cameras.cleanup()
            await runner.cleanup()


if __name__ == '__main__':
    logging.basicConfig(level=logging.INFO, format='%(levelname)s %(message)s')
    quiet_logs.install()
    app_memory.large_apart()
    # The signal arrives as GracefulExit once everything is cleaned up, as in aiohttp's own run_app: a normal stop.
    with contextlib.suppress(web.GracefulExit):
        asyncio.run(main())
