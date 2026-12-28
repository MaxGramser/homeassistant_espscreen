"""What the editor opens with and follows: every screen with its layout, its updates and its state (docs/PAGES.md)."""
import asyncio
import contextlib
import json

from aiohttp import web

import build_server
import claude_skill
import doorbell
import header_bar
import layoutbot
import map_card
import tile_icons
from core import (alert_reference, backgrounds, BUILTIN, builtin_name, controls_catalogue, is_key, SHAPES, state_message, state_word)
from i18n import shown, t
from routes.editor import Controller
from routes.screen_view import ScreenView, status_text


class Inventory(Controller):
    def routes(self):
        return [
            web.get('/api/screens/{inbox}/inspect', self.inspect),
            web.get('/api/inventory', self.view),
            web.get('/api/events', self.events),
        ]

    def changing(self, screens=None):
        """Screens and update status: everything that changes while the page is open."""
        if screens is None:
            screens = self.manager.screens()
        view = ScreenView(self.manager, self.editor.features['plugins'])
        for screen in screens:
            view.fill(screen)
        profiles = view.profiles
        return {'csrf': self.editor.csrf, 'connected': self.manager.ha.online, 'screens': screens,
                'editor_features': self.editor.features,
                'pending': self.manager.pending_profiles(screens, profiles),
                'updates': self.manager.updates.summary(screens, profiles),
                # The app's build line (docs/BUILDS.md): every build that runs, waits or ended last, and per screen the one
                # on its way (Manager.builds), from one look at the line, so the editor has one source for every build.
                'line': self.manager.build_queue.payload(),
                'builds': self.manager.builds(screens, profiles),
                # The build server: paired or not, there or not, on or off, what it builds (build_server/).
                'build_server': self.manager.build_server.view(),
                # The ESPHome every screen builds with here, the image's (screen_manager/Dockerfile): Settings, Builds says
                # it, for whoever builds a screen elsewhere (docs/RELEASING.md, "ESPHome versions").
                'esphome': build_server.esphome_version() or None,
                # What the builds left in /data, the automatic clean-up and whether the page offers one (build_files.py).
                'build_files': self.manager.build_files.view(),
                # Whether a build here has the memory it needs, said before a build starts (docs/BUILDS.md, "Before a
                # build"): tight without a build server, the editor warns where builds are started.
                'build_room': self.manager.build_room(),
                # The editor's bundle this app serves (static/index.html): a page that runs another one reloads itself
                # once nothing is in progress (web/src/stores/editor-version.ts).
                'editor': self.editor.bundle(),
                # What this app shares about plugins (plugin_likes.py): the likes' yes, counting, whether cards ask.
                'plugin_sharing': self.manager.plugins.liker.view() if self.editor.features['plugins'] else None,
                # The live streams of every screen together against the most the app serves (live_stream.py): the
                # camera card says them, so whoever adds a ninth knows why it shows its stills.
                'live_streams': self.manager.live.usage(),
                # Whether the editor shows Layoutbot (Settings -> Layoutbot): live, so every open editor follows.
                'layoutbot_on': self.manager.layoutbot.on,
                'language': self.manager.region.view()}

    async def seen_pending(self, payload):
        """Marks each screen that waits for pairing that Home Assistant has found on the network (`seen`); the rest is
        not on the Wi-Fi (yet). Nothing is marked while Home Assistant cannot be asked."""
        if not payload.get('pending'):
            return payload
        try:
            names = await asyncio.wait_for(self.manager.ha.discovered_esphome(), 4)
        except Exception:  # noqa: BLE001 - the list is a help, never a reason for the inventory to fail
            return payload
        for entry in payload['pending']:
            entry['seen'] = str(entry.get('node') or '').lower() in names
            # This app adds it itself (app 0.4.73): `adding` while it does, `failed` when Home Assistant asked something
            # only the person can answer.
            entry['pairing'] = self.manager.pairing.state.get(entry.get('node'))
        return payload

    async def view(self, request):
        if request.query.get('light') == '1':
            # The page polls the light form; entities, backgrounds and icons (~100 KB) only on demand.
            return web.json_response(await self.seen_pending(self.changing()))
        screens, entities = self.manager.inventory()
        payload = await self.seen_pending(self.changing(screens))
        # A screen whose taps Home Assistant ignores because it may not perform actions (app 0.4.63): the editor says how
        # to allow them.
        blocked = await self.manager.ha.actions_blocked() if hasattr(self.manager.ha, 'actions_blocked') else set()
        for screen in payload['screens']:
            if screen.get('device_id') in blocked:
                screen['actions_blocked'] = True
        payload['entities'] = entities
        payload['boards'] = {key: {'form': shape.get('form', 'rectangle'), 'spacing': shape.get('spacing', {})}
                             for key, shape in SHAPES.items() if '/' not in key}
        # The device trackers a map card can show beside its person (app 0.4.35): no tiles of their own.
        payload['trackers'] = map_card.trackers(self.manager.ha.states)
        # Labels and help in the editor's language (app 0.2.90); ids and keys stay as they are.
        payload['backgrounds'] = backgrounds()
        payload['controls'] = controls_catalogue()
        payload['icons'] = tile_icons.editor()
        payload['alerts'] = alert_reference()
        # The doorbell's event, and the doorbells this Home Assistant has, for the wizard to offer first (docs/DOORBELL.md).
        payload['doorbell'] = {**doorbell.reference(), 'suggestions': doorbell.suggestions(self.manager.ha.states, self.manager.registry_index(), self.manager.device_entries)}
        payload['signals'] = self.manager.signals.view()  # a part of Events per source, and its wizard (docs/SIGNALS.md)
        # What's new for the Update badge: here only, not in every live update (app 0.2.78).
        payload['changelog'] = self.manager.updates.changelog
        payload['claude_skill'] = claude_skill.status(self.manager.skill_dir)
        # Layoutbot (docs/LAYOUTBOT.md): the AI Tasks of this Home Assistant that can make data; the editor shows the bot
        # only when there is one.
        payload['layoutbot'] = layoutbot.agents(self.manager.ha.states)
        payload['video'] = self.manager.video_status()
        # The name in the editor's language for the library, and as the screens show it for the mockup (app 0.2.90).
        payload['builtin'] = [{'id': key, 'name': builtin_name(key, t), 'screen_name': builtin_name(key),
                               'device': t('addon.labels.built_into_screen'), 'area': '', 'state': 'ok'} for key in BUILTIN]
        payload['header'] = {**header_bar.catalogue(), 'suggestions': {
            screen['id']: header_bar.suggestions(screen, entities, self.manager.ha.states, self.manager.registry_index()) for screen in payload['screens']}}
        return web.json_response(payload)

    async def events(self, request):
        """Server-sent events: pushes the light inventory whenever it changes, so the page need not poll."""
        response = web.StreamResponse(headers={'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store',
                                               'X-Accel-Buffering': 'no', 'X-Content-Type-Options': 'nosniff'})
        await response.prepare(request)
        wake, sent = asyncio.Event(), None
        wake.set()  # first event goes out right away
        self.manager.listeners.add(wake)
        try:
            while True:
                # Sync results are pushed at once; updater phases are picked up by the 3 s check.
                with contextlib.suppress(TimeoutError):
                    await asyncio.wait_for(wake.wait(), 3)
                wake.clear()
                body = json.dumps(self.changing(), ensure_ascii=False)
                if body != sent:
                    await response.write(f'data: {body}\n\n'.encode())
                    sent = body
                else:
                    # A ping the page hears (a comment it would not), so it knows a stream gone silent is dead
                    # (web/src/stores/inventory.ts SILENT_MS); an older page's onmessage never sees it.
                    await response.write(b'event: ping\ndata: {}\n\n')
        except (ConnectionResetError, asyncio.CancelledError):
            pass
        finally:
            self.manager.listeners.discard(wake)
        return response

    async def inspect(self, request):
        screen=self.manager.screen(request.match_info['inbox'])
        inbox=self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        if screen is None: raise ValueError(t('addon.errors.unknown_screen'))
        layout=self.manager.layouts.get(inbox,{'tiles':[]})
        return web.json_response({'screen':{**screen, 'status':status_text(screen.get('status'))},
            'delivery':shown(self.manager.status.get(inbox)), 'layout':layout,
            'tiles':[{'entity':t['entity'],'state':self.manager.ha.states.get(t['entity'],{}).get('state'),
                      # Home Assistant's word for the state, as its own pages show it ("Heat/Cool", app 0.2.67).
                      'word':state_word(t['entity'],self.manager.ha.states.get(t['entity'],{}).get('state'),self.manager.ha.states.get(t['entity'],{}).get('attributes'),
                                        self.manager.registry_index().get(t['entity']),getattr(self.manager.ha,'state_words',None)),
                      'attributes':state_message(i,t,self.manager.ha.states)['a'],
                      'options':t.get('options',{}),
                      # Which tile: an entity may be on several (firmware 0.16.0+); a key has no slot, its place instead.
                      'slot':t.get('slot',-1),**({'in':t['in'],'key':t['key']} if is_key(t) else {})} for i,t in enumerate(layout['tiles'])]})
