"""Calls between screens and into Zoom: who rings whom, whose media go where, and when it is over (calls.py,
zoom_calls.py, docs/ZOOM.md)."""
import asyncio
import json
import logging
import os
import time
from datetime import datetime
from pathlib import Path

import calls
import i18n
import screen_source
import signals
import zoom_calls
from i18n import screen_t
from updates import entry_host as esphome_entry_host

LOG = logging.getLogger('screen_manager')

CALL_FEATURE = 'call'
CALL_ICON = 'F03F2'  # phone


def glyph_of(code):
    """An MDI icon's code as the glyph a screen draws."""
    return chr(int(code, 16))


class Calls:
    def boot_calls(self):
        self.calls = calls.Calls()
        self.call_cameras_off = set()  # nodes in a call whose camera is off
        self.call_without = {}         # node -> what it starts its call without (zoom_calls.MIC_OFF ...), asked by an automation
        self.call_switches = {}        # the voice switch of each call that is up, by its key
        self.call_direct = {}          # {node: token} of each call whose media go straight between its screens, by its key
        self.call_relayed = set()      # keys of calls a screen could not reach the other for: through this app from then on
        self.call_ready = {}           # the cameras kept running while a video call rings, by its key (call_prepare)
        screen_source.provider = self.call_rtsp
        self.zoom = zoom_calls.Zoom(self.live, lambda said: self.ha.call_events.put_nowait(said),
                                    zone=lambda: self.ha.time_zone, room=self.zoom_room)  # docs/ZOOM.md

    # ---- Calls between screens (calls.py is the state machine; docs/CALLS.md) ----
    def call_screens(self):
        """The screens that can be in a call: online ones say `call` in their hello, offline ones keep their last word."""
        out = {}
        for screen in self.screens():
            node = screen.get('node')
            if not node:
                continue
            sender = self.page_senders.get(screen['id'])
            features = getattr(sender, 'features', ()) or ()
            if sender is not None and CALL_FEATURE not in features:
                continue
            caps = self.caps_of_screen(screen) or {}
            out[node] = {'screen': screen, 'name': self.labels.get(screen.get('device_id')) or screen.get('name') or node,
                         'icon': CALL_ICON, 'hears': bool(caps.get('microphone')), 'speaks': bool(caps.get('speaker')),
                         'shows': bool(caps.get('live')),
                         'films': bool(caps.get('camera') and self.call_can_film(node)),
                         'online': bool(screen.get('online')), 'quiet': self.call_quiet(screen),
                         'direct': calls.DIRECT_FEATURE in features and self.call_switch_on(screen, calls.DIRECT_SWITCH),
                         'ip': screen.get('ip') or ''}
        return out

    def call_ends(self):
        """Everything a call can be with: the screens, and the Zoom meetings while a bridge is connected (docs/ZOOM.md)."""
        return {**self.call_screens(), **self.zoom.ends()}

    def call_switch_on(self, screen, switch):
        """Whether one of the screen's own call switches is on (calls.switch_on)."""
        device = screen.get('device_id')
        if not device:
            return False
        return calls.switch_on([item for item in getattr(self.ha, 'registry', None) or [] if isinstance(item, dict) and item.get('device_id') == device],
                               getattr(self.ha, 'states', None), switch)

    def call_quiet(self, screen):
        """Whether the screen's switch Do not disturb is on."""
        return self.call_switch_on(screen, calls.QUIET_SWITCH)

    def call_can_film(self, node):
        return screen_source.url_of(screen_source.PREFIX + node) is not None

    def call_rtsp(self, node):
        """The address of a screen's own video server, from its IP and its API key; None without either."""
        screen = next((s for s in self.screens() if s.get('node') == node), None)
        key = self.call_api_key(screen)
        return screen_source.rtsp_url(screen['ip'], key) if screen and screen.get('ip') and key else None

    def entry_host(self, screen):
        """The address Home Assistant's ESPHome integration reaches a screen at (its entry's host), for a screen without the
        IP address sensor, one on Ethernet (GitHub #551); None when it cannot be read."""
        device = next((d for d in getattr(self.ha, 'devices', None) or [] if isinstance(d, dict) and d.get('id') == (screen or {}).get('device_id')), None)
        if not device:
            return None
        try:
            entries = json.loads((Path(os.environ.get('HA_CONFIG', '/homeassistant')) / '.storage/core.config_entries').read_text())
        except (OSError, ValueError):
            return None
        return esphome_entry_host(entries, set(device.get('config_entries') or ()))

    def call_api_key(self, screen):
        """A screen's API key: from the profile this app keeps for it, else from Home Assistant's own record of it."""
        if not screen:
            return None
        profile = next((meta for meta in self.firmware.profile_names().values() if meta.get('node') == screen.get('node')), None)
        if profile and profile.get('api_key'):
            return profile['api_key']
        try:
            import json as jsonlib
            entries = jsonlib.loads((Path(os.environ.get('HA_CONFIG', '/homeassistant')) / '.storage/core.config_entries').read_text())
        except (OSError, ValueError):
            return None
        for entry in entries.get('data', {}).get('entries', []):
            data = entry.get('data') or {}
            if entry.get('domain') == 'esphome' and data.get('host') == screen.get('ip'):
                return data.get('noise_psk')
        return None

    async def call_door(self, nodes, rings):
        """A doorbell's ring goes before a call (docs/CALLS.md): a screen in a call that shows one holds it, muted on both
        ends, and the call is there again once no ring shows on that screen any more."""
        for node in nodes:
            if node and (rings or not self.doorbells.rings_at(node)):
                await self.call_send(self.calls.door(node, rings))

    async def call_send(self, outs):
        """What calls.py said: each state to its screen with what it needs, each event into Home Assistant."""
        known = self.call_ends()
        for out in outs:
            if isinstance(out, calls.Fire):
                await self.ha.fire(out.event, out.data)
                continue
            if out.state == calls.END:
                self.call_switches.pop(out.key, None)
                self.call_direct.pop(out.key, None)
                self.call_relayed.discard(out.key)
                if self.call_without.pop(out.node, 0) & zoom_calls.CAMERA_OFF:
                    self.call_cameras_off.discard(out.node)
            self.call_prepare(out, known)
            mine = known.get(out.node)
            if out.node.startswith(zoom_calls.PREFIX):
                await self.zoom.say(out, self.call_voice_to(out.node, out.key, known) if out.state == calls.LIVE else None,
                                    camera=out.peer not in self.call_cameras_off and bool((known.get(out.peer) or {}).get('films')),
                                    mic=not self.call_without.get(out.peer, 0) & zoom_calls.MIC_OFF)
                continue
            if not mine:
                continue
            peer = known.get(out.peer) or {}
            message = calls.message(out, name=peer.get('name', out.peer), icon=glyph_of(peer.get('icon') or CALL_ICON))
            if out.state == calls.LIVE and out.peer.startswith(zoom_calls.PREFIX):
                message['zm'] = 1
            if out.state in (calls.OUT, calls.LIVE) and self.call_without.get(out.node):
                message['mu'] = self.call_without[out.node]  # with both: the screen takes the first that reaches it
            if out.state == calls.RING:
                # The tone this screen rings with (docs/SOUNDS.md): a file it downloads once and keeps, or `none`.
                base = await self.link_base(mine['screen'])
                if base:
                    message['rt'] = self.sounds.link('call', base, mine['screen']['id'])
            # Straight between the two screens where both can and neither said it could not reach the other
            # (docs/CALLS.md, "Screen to screen"): each serves under its token and fetches the other's. Whether two
            # addresses reach each other cannot be told from here, so the attempt decides and a screen says `direct`.
            direct = (out.state == calls.LIVE and out.key not in self.call_relayed and mine.get('direct') and peer.get('direct')
                      and mine.get('ip') and peer.get('ip'))
            if direct:
                tokens = self.call_direct.setdefault(out.key, calls.direct_tokens(out.node, out.peer))
                video = out.video and out.peer not in self.call_cameras_off and peer.get('films')
                message['ds'] = tokens[out.node]
                message['l'] = calls.direct_link(peer['ip'], tokens[out.peer])
                message['vd'] = int(bool(video))
                message['pc'] = int(bool(video))
                switch = self.call_switch(out.key, known)
                if switch is not None:
                    message.update(switch.keys())
            elif out.state == calls.LIVE:
                base = await self.link_base(mine['screen'])
                if base:
                    video = out.video and out.peer not in self.call_cameras_off and peer.get('films')
                    source = (screen_source.PREFIX if video else screen_source.VOICE_PREFIX) + out.peer
                    token = self.live.link(source, None, sound=True, screen=mine['screen']['id'], turn=self.picture_turn_of(mine['screen']['id']), talk=True, cover=True)
                    message['l'] = f'{base}/camera/{token}.mjpeg'
                    message['vd'] = int(bool(video))
                    message['pc'] = int(bool(video))
                    talk = self.talks.link(f'call:{out.node}', screen=mine['screen']['id'], into=self.call_voice_to(out.node, out.key, known))
                    message['tk'] = f'{base}/camera/{talk}/talk'
                    # The call's voice switching and echo cancelling, for the small keys (docs/CALLS.md, "Echo").
                    switch = self.call_switch(out.key, known)
                    if switch is not None:
                        message.update(switch.keys())
            await self.send_auxiliary(mine['screen']['id'], message, self.transport(mine['screen']['id'], mine['screen']), self.page_scope(mine['screen']['id']))
            if message.get('zm'):
                await self.zoom.tell_room()  # who came while the screen was still dialling

    async def zoom_room(self, node, messages):
        """Who is in a Zoom meeting, to the screen in it, where its firmware shows them (docs/ZOOM.md, "The panel")."""
        mine = self.call_ends().get(node)
        if not mine or mine.get('guest'):
            return
        inbox = mine['screen']['id']
        if zoom_calls.FEATURE in (getattr(self.page_senders.get(inbox), 'features', None) or ()):
            for message in messages:
                await self.send_auxiliary(inbox, message, self.transport(inbox, mine['screen']), self.page_scope(inbox))

    async def zoom_moments_loop(self):
        """A meeting's planned time, its real start and its end, into Home Assistant for its automations (docs/ZOOM.md, "In an
        automation"). Looked at every two seconds in the list the bridge sent; a bridge that is away says nothing."""
        moments = zoom_calls.Moments(self.zoom.clock())
        while True:
            await asyncio.sleep(2)
            try:
                if self.zoom.listed:
                    for event, fields in moments.look(self.zoom.rows, self.zoom.clock(), self.ha.time_zone):
                        await self.signals.tell('zoom', event, fields)
            except Exception as err:  # noqa: BLE001 - Home Assistant is away: the next one counts
                LOG.warning('Zoom: a meeting\'s moment was not sent: %r', err)

    def zoom_source(self):
        """Zoom for automations (signals.py). Its calls are placed by the call loop, as a finger's are."""
        def can(screen, action):
            # A firmware from before `mu` would open its microphone all the same: it is not asked.
            return (zoom_calls.FEATURE in (getattr(self.page_senders.get(screen['id']), 'features', None) or ())
                    and bool((self.call_ends().get(screen.get('node')) or {}).get('online')))

        async def do(action, given, screens):
            self.ha.call_events.put_nowait({'zoom': {'action': action, 'given': given, 'nodes': [screen['node'] for screen in screens]}})
        return signals.built_in('zoom', 'Zoom', glyph_of('F0567'), zoom_calls.SIGNALS, i18n.TRANSLATIONS, can=can, do=do, there=self.zoom.known)

    async def zoom_do(self, action, given, nodes):
        """A screen goes into a meeting as if a finger had dialled it, without its microphone, sound and camera unless the
        automation turned them on; one in a call stays in it. Or the screens leave their meeting; no other call ends."""
        if action == zoom_calls.LEAVE:
            for call in list(self.calls.calls.values()):
                if call.callee.startswith(zoom_calls.PREFIX) and call.caller in nodes:
                    await self.call_report({'screen': call.caller, 'action': 'end' if call.answered is not None else 'cancel', 'key': call.key})
            return
        node, (meeting, without) = nodes[0], zoom_calls.joining(given)
        if meeting == zoom_calls.NEXT:
            meeting = (self.zoom.next() or [None])[0]
        if meeting not in self.call_ends():
            LOG.warning('Zoom: that meeting is not in the list of these hours, or the bridge is away; %s does not join', node)
            return
        if self.calls.of(node) is not None:
            LOG.info('Zoom: %s is in a call already', node)
            return
        self.call_without[node] = without
        if without & zoom_calls.CAMERA_OFF:
            self.call_cameras_off.add(node)
        LOG.info('Zoom: %s joins (microphone %s, sound %s, camera %s)', node,
                 *('off' if without & bit else 'on' for bit in (zoom_calls.MIC_OFF, zoom_calls.SPEAKER_OFF, zoom_calls.CAMERA_OFF)))
        await self.call_send(self.calls.dial(node, meeting, True, time.monotonic()))

    async def zoom_tile_loop(self):
        """A Call tile set to the next Zoom meeting says which and when (docs/ZOOM.md, "The next meeting"): looked at every
        ten seconds, sent when its words change or its screen starts over. Without a bridge nothing is worked out."""
        told = {}
        while True:
            await asyncio.sleep(10)
            try:
                if self.zoom.ws is None and not told:
                    continue
                now, zone, found = self.zoom.clock(), self.ha.time_zone, self.zoom.next()
                for inbox, layout in list(self.layouts.items()):
                    sender = self.page_senders.get(inbox)
                    if zoom_calls.FEATURE not in (getattr(sender, 'features', None) or ()) or not any(
                            (tile.get('options') or {}).get('call_to') == zoom_calls.NEXT for tile in layout.get('tiles') or []):
                        told.pop(inbox, None)
                        continue
                    screen = next((s for s in self.screens() if s['id'] == inbox), None)
                    if not screen:
                        continue
                    speaks = i18n.SCREEN.set(i18n.screen_context(screen))
                    try:
                        line = zoom_calls.next_line(found, now, screen_t, lambda start: i18n.screen_clock(
                            *datetime.fromtimestamp(start, zone).timetuple()[3:5]))
                    finally:
                        i18n.SCREEN.reset(speaks)
                    said = (sender.session, line)
                    if told.get(inbox) != said and await self.send_auxiliary(
                            inbox, {'v': 1, 'op': 'room', 'nx': line, 'go': int(found is not None)}, self.transport(inbox, screen), self.page_scope(inbox)):
                        told[inbox] = said
            except Exception as err:  # noqa: BLE001 - a tile's line must not end the loop
                LOG.warning('Zoom: the next meeting\'s tile: %r', err)

    def call_prepare(self, out, known):
        """The cameras of a video call start while it rings (docs/CALLS.md, "Ready before the answer"): this app reads
        both screens' video from the first ring, as it will in the call, so each camera, its encoder and this app's
        decoder stand when the call is answered and the first picture is there at once. Nobody sees a picture before the
        answer: a source without a link sends nothing to a glass. A call that ends unanswered lets the cameras go, and
        they stop and give their memory back by themselves (Screen camera 0.7.0). Not for a call straight between the
        two screens, which this app's sources have no part in."""
        if out.state in (calls.OUT, calls.RING):
            mine, peer = known.get(out.node) or {}, known.get(out.peer) or {}
            if not out.video or out.key in self.call_ready or (mine.get('direct') and peer.get('direct') and out.key not in self.call_relayed):
                return
            self.call_ready[out.key] = [self.live.keep(screen_source.PREFIX + node) for node, facts in ((out.node, mine), (out.peer, peer))
                                        if facts.get('films') and node not in self.call_cameras_off]
        elif out.key in self.call_ready:
            # Live: the screens open their links within a moment, and each source lingers that long. Ended: nobody will.
            self.live.let_go(self.call_ready.pop(out.key))

    def call_switch(self, key, known):
        """The voice switch of the call `key`, made when its first end goes live; None once the call is gone."""
        call = self.calls.calls.get(key)
        if key not in self.call_switches and call:
            cancels = [each for each in (call.caller, call.callee) if each in known and (known[each].get('guest') or (self.caps_of_screen(known[each]['screen']) or {}).get('echo_cancel'))]
            self.call_switches[key] = calls.VoiceSwitch(call.caller, call.callee, cancels)
        return self.call_switches.get(key)

    def call_voice_to(self, node, key, known):
        """Where `node`'s voice goes: through the call's voice switch, to whichever stream of it the other end listens to."""
        switch = self.call_switch(key, known)

        def feed(data):
            part = switch.feed(node, data, time.monotonic()) if switch else data
            for entity in (screen_source.PREFIX + node, screen_source.VOICE_PREFIX + node):
                source = self.live.sources.get(entity)
                if source is not None:
                    source.voice(part)
        return feed

    async def call_report(self, data):
        """esphome.screen_call: what a finger did on a screen."""
        node, action, key = str(data.get('screen') or '').replace('_', '-'), data.get('action'), data.get('key') or ''
        to, video, now = str(data.get('to') or ''), str(data.get('video')) == '1', time.monotonic()
        known = self.call_ends()
        if action == 'list':
            rows = self.calls.contacts(node, known)
            self.calls.seen(node)
            for row in rows:
                row['i'] = glyph_of(row['i'] or CALL_ICON)
            mine = known.get(node)
            if mine:
                for part in calls.contacts_messages(rows):
                    await self.send_auxiliary(mine['screen']['id'], part, self.transport(mine['screen']['id'], mine['screen']), self.page_scope(mine['screen']['id']))
            return
        if action == 'dial':
            if to == zoom_calls.NEXT:
                found = self.zoom.next()
                if found is None:
                    return
                to = found[0]
            target = known.get(to)
            await self.call_send(self.calls.dial(node, to, video, now, reachable=bool(target and target['online']), quiet=bool(target and target['quiet'])))
        elif action == 'answer':
            await self.call_send(self.calls.answer(key, node, now))
        elif action == 'decline':
            await self.call_send(self.calls.decline(key, node, now))
        elif action in ('cancel', 'end'):
            call = self.calls.calls.get(key)
            await self.call_send(self.calls.hang_up(key, node, now))
            if call:
                self.call_cameras_off.discard(call.caller)
                self.call_cameras_off.discard(call.callee)
        elif action in ('switch', 'echo'):
            # A small key of the call (voice switching, echo cancelling), or a screen's own switch as the call goes live:
            # for the call, so both screens hear it.
            call = self.calls.of(node)
            switch = self.call_switches.get(call.key) if call else None
            if switch is not None:
                switch.turn(action, video)
                for each in (call.caller, call.callee):
                    mine = known.get(each)
                    if mine and not mine.get('guest'):
                        await self.send_auxiliary(mine['screen']['id'], calls.choices_message(call.key, switch.keys()),
                                                  self.transport(mine['screen']['id'], mine['screen']), self.page_scope(mine['screen']['id']))
        elif action == 'direct' and not video:
            # A screen could not reach the other, or nothing came from it: the call goes on through this app.
            call = self.calls.of(node)
            if call and call.key not in self.call_relayed:
                LOG.info('Call %s: %s could not reach the other screen, its media go through the app', call.key, node)
                self.call_relayed.add(call.key)
                self.call_direct.pop(call.key, None)
                await self.call_send([calls.Say(call.caller, call.key, calls.LIVE, call.callee, call.video),
                                      calls.Say(call.callee, call.key, calls.LIVE, call.caller, call.video)])
        elif action == 'tap':
            # A finger on the other's picture: a Zoom meeting pins who stands there; another screen has nothing to pin.
            call = self.calls.of(node)
            if call and call.other(node).startswith(zoom_calls.PREFIX):
                await self.zoom.tap(call.key, to)
        elif action in ('zoom', 'mic'):
            # A key of a Zoom call's panel, or its microphone key: Zoom shows the others that this screen is muted.
            call = self.calls.of(node)
            if call and call.other(node).startswith(zoom_calls.PREFIX):
                await self.zoom.do(call.key, to if action == 'zoom' else f'mic {int(video)}')
        elif action == 'camera':
            call = self.calls.of(node)
            if call:
                (self.call_cameras_off.discard if video else self.call_cameras_off.add)(node)
                await self.call_send([calls.Say(call.other(node), call.key, calls.LIVE, node, call.video)])

    async def call_loop(self):
        while True:
            # With no call up nothing runs here but this wait: no pull, no thread, no poll (docs/CALLS.md).
            try:
                data = await asyncio.wait_for(self.ha.call_events.get(), 1 if self.calls.calls else None)
            except asyncio.TimeoutError:
                data = None
            try:
                if data is not None and 'zoom' in data:
                    await self.zoom_do(**data['zoom'])
                elif data is not None:
                    await self.call_report(data)
                now = time.monotonic()
                if not self.calls.calls:
                    continue
                await self.call_send(self.calls.tick(now))
                online = {node for node, facts in self.call_ends().items() if facts['online']}
                for call in list(self.calls.calls.values()):
                    for node in (call.caller, call.callee):
                        if node not in online:
                            await self.call_send(self.calls.gone(node, now))
            except Exception as err:  # noqa: BLE001 - one call that fails must not end the others
                LOG.exception('Calls: %r', err)
