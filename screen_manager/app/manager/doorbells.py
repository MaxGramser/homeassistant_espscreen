"""A ring at the door: which screens show it, the voice both ways, the door's lock and who answered (doorbell.py,
docs/DOORBELL.md)."""
import asyncio
import logging
import time

import calls
import doorbell
import picture_question
from core import alert_screen_choice, alert_screen_names, board_of, BROADCAST_DISMISS, BROADCAST_SHOW, has_module

LOG = logging.getLogger('screen_manager')


class Doorbells:
    def boot_doorbells(self):
        # The rings of doorbells and the last one nobody answered (doorbell.py, docs/DOORBELL.md).
        self.doorbells = doorbell.Doorbells()

    def doorbell_kind(self, screen):
        """What a ring does on this screen (docs/DOORBELL.md): `view`, the doorbell's camera live (its hello says `doorbell`,
        else a P4 that streams with the board's module), `picture`, the camera's alert with its picture, or `plain`, the alert
        alone (a board that draws no pictures)."""
        sender = self.page_senders.get(self.aliases.get(screen.get('id'), screen.get('id')))
        if sender is not None and getattr(sender, 'protocol', None) is not None:
            view = doorbell.FEATURE in (getattr(sender, 'features', None) or ())
        else:
            view = has_module(screen, 'doorbell') and self.live_camera(screen)
        return 'view' if view else 'picture' if picture_question.board_boxes(board_of(screen)) else 'plain'

    def doorbell_screens(self):
        """The screens a ring goes to: online, reachable, and their hello said `doorbell` (module doorbell, a P4)."""
        out = []
        for screen in self.screens():
            sender = self.page_senders.get(screen['id'])
            if screen.get('online') and sender and doorbell.FEATURE in (getattr(sender, 'features', ()) or ()) and self.transport(screen['id'], screen):
                out.append(screen)
        return out

    async def doorbell_send(self, screens, message):
        """`message` to each of `screens`, or `message(screen)` for a message of each one's own: how many took it."""
        results = await asyncio.gather(*(self.send_auxiliary(screen['id'], message(screen) if callable(message) else message,
                                                             self.transport(screen['id'], screen), self.page_scope(screen['id']))
                                         for screen in screens), return_exceptions=True)
        return sum(1 for result in results if result is True)

    async def doorbell_link(self, screen, camera):
        """The stream of `camera` for the ring's view on `screen`, made as the event comes: the screen opens it at once,
        where asking for one took 1.3 s of a ring's 1.54 s to its first picture (docs/PLATFORM_PLAN.md 4.9). Its room
        comes with the screen's first open (?room=WxH). None without an address for this app on its network."""
        base = await self.link_base(screen)
        if not base:
            return None
        sound = bool((self.caps_of_screen(screen) or {}).get('speaker'))
        token = self.live.link(camera, None, sound=sound, screen=screen['id'], turn=self.picture_turn_of(screen['id']))
        return f'{base}/camera/{token}.mjpeg'

    async def doorbell_talk(self, screen, camera):
        """The Talk link of `camera` for the ring's view on `screen`, or None when the view has no Talk key: a screen without
        a microphone, a camera Home Assistant offers no two-way audio for (camera/capabilities, Settings > Labs, 2026.11 and
        later; docs/DOORBELL.md), or no address for this app on its network."""
        talks = self.talks.sink is not None or await self.camera_talks(camera)  # the bench's stand-in talks to any camera
        if not (self.caps_of_screen(screen) or {}).get('microphone') or not talks:
            return None
        base = await self.link_base(screen)
        return f'{base}/camera/{self.talks.link(camera, screen=screen["id"], turned=self.door_switch(camera))}/talk' if base else None

    def door_switch(self, camera):
        """The doorbell's Talk is always switched: while someone speaks at the door the screen's microphone goes down, so the
        doorbell's own echo does not come back (docs/CALLS.md)."""
        def turned(data):
            source = self.live.sources.get(camera)
            recent = source is not None and time.monotonic() - source.loud_at < calls.HOLD_SECONDS
            return calls.scaled(data, calls.DUCK) if recent else data
        return turned

    async def camera_talks(self, camera):
        """Whether Home Assistant offers two-way audio for `camera`; False on an older Home Assistant, whose camera/capabilities
        has no such key, and when it does not answer."""
        try:
            found = await self.ha.request('camera/capabilities', entity_id=camera)
        except Exception as err:  # noqa: BLE001 - a Home Assistant without it: no Talk key
            LOG.debug('camera/capabilities for %s: %s', camera, err)
            return False
        return bool(isinstance(found, dict) and found.get('two_way_audio'))

    async def doorbell_show(self, data):
        """esp_screens_doorbell (docs/DOORBELL.md): the doorbell's camera on the screens the event names, every screen
        without a name. A screen that draws a doorbell opens the camera live with its sound and a chime; any other gets
        the camera's alert. What the reply of Events, Try it shows: sent (views), alerts, skipped, failed, unknown."""
        camera, title, timeout, unusable = doorbell.request(data)
        if camera is None:
            LOG.warning('%s: no camera (camera.<name>), nothing sent', doorbell.SHOW)
            return {'sent': 0, 'alerts': 0, 'skipped': 0, 'failed': 0, 'unusable': unusable}
        door, door_unusable = doorbell.door_of(data)
        sound, sound_unusable = doorbell.sound_of(data)
        chime, chime_unusable = doorbell.sound_of(data, 'chime')
        keep, keep_unusable = doorbell.keep_of(data)
        unusable = unusable + door_unusable + sound_unusable + chime_unusable + keep_unusable
        if door and door.get('lock'):
            blocked = doorbell.door_blocked(door['lock'], self.ha.states, self.registry_index().get(door['lock']))
            if blocked:
                LOG.warning('%s: %s %s, so the view has no door key', doorbell.SHOW, door['lock'], blocked)
                door = None
        paired = self.screens()
        wanted, usable = alert_screen_names(data)
        if not usable:
            LOG.warning('%s: unusable screen, sent to no screen', doorbell.SHOW)
            return {'sent': 0, 'alerts': 0, 'skipped': 0, 'failed': 0, 'unusable': unusable + ['screen']}
        screens, unknown = alert_screen_choice(paired, wanted) if wanted else (paired, [])
        if unknown:
            LOG.warning('%s: no screen called %s', doorbell.SHOW, ', '.join(unknown))
        views = [screen for screen in self.doorbell_screens() if screen['id'] in {s['id'] for s in screens}]
        others = [screen for screen in screens if screen not in views and screen.get('node')]
        name = title or doorbell.name_of(camera, self.device_name_of(camera), self.ha.states)
        # The screens may open this camera now (camera_allowed), as after an alert with its picture.
        self.alert_cameras[camera] = time.monotonic()
        key = self.doorbells.start(camera, name, timeout, [screen['id'] for screen in views], [screen['node'] for screen in others],
                                   door, [screen.get('node') for screen in views if screen.get('node')], sound, chime, keep)
        links = dict(zip((screen['id'] for screen in views),
                         await asyncio.gather(*(self.doorbell_link(screen, camera) for screen in views))))
        talks = dict(zip((screen['id'] for screen in views),
                         await asyncio.gather(*(self.doorbell_talk(screen, camera) for screen in views))))
        chimes = dict(zip((screen['id'] for screen in views),
                          await asyncio.gather(*(self.sound_link('doorbell', screen) for screen in views))))
        if any(links.values()):
            self.live.warm(camera)  # its first picture on its way before the first screen opens its link
        state = self.doorbell_lock_state(door)
        await self.call_door([screen.get('node') for screen in views], True)
        sent = await self.doorbell_send(views, lambda screen: self.doorbells.message(key, door_state=state, link=links.get(screen['id']),
                                                                                  talk=talks.get(screen['id']), chime=chimes.get(screen['id']))) if views else 0
        if door and door.get('lock') and views:
            asyncio.ensure_future(self.doorbell_follow_lock(key))
        alerts = {'sent': 0, 'skipped': 0, 'failed': 0}
        if others:
            alerts = await self.broadcast(BROADCAST_SHOW, {'title': name, 'icon': doorbell.ALERT_ICON, 'camera': camera,
                                                           'timeout': timeout, 'screen': [screen['node'] for screen in others]},
                                          sound_kind='doorbell' if chime is not False else None, ring=True)
        LOG.info('%s: %s on %d screens with its view, %d with its alert', doorbell.SHOW, camera, sent, alerts.get('sent', 0))
        asyncio.ensure_future(self.doorbell_unanswered(key, timeout))
        result = {'sent': sent, 'alerts': alerts.get('sent', 0), 'skipped': alerts.get('skipped', 0) + len(views) - sent,
                  'failed': alerts.get('failed', 0), 'unusable': unusable}
        if wanted:
            result['unknown'] = unknown
        return result

    async def doorbell_close(self, key, views, alerts):
        """A ring ends: its view closes on `views` (inboxes), its alert on `alerts` (nodes)."""
        screens = [screen for screen in self.screens() if screen['id'] in set(views) and self.transport(screen['id'], screen)]
        nodes = [screen.get('node') for screen in self.screens() if screen['id'] in set(views)]
        self.doorbells.gone(key, nodes)
        closed = await self.doorbell_send(screens, self.doorbells.message(key, close=True)) if screens else 0
        await self.call_door(nodes, False)
        if alerts:
            await self.broadcast(BROADCAST_DISMISS, {'screen': list(alerts)}, ring=True)
        return closed

    async def doorbell_dismiss(self, data):
        """esp_screens_dismiss_doorbell: every ring nobody answered yet closes on every screen."""
        for key in self.doorbells.open():
            views, alerts = self.doorbells.answered(key)
            closed = await self.doorbell_close(key, views, alerts)
            LOG.info('%s: closed on %d screens', doorbell.DISMISS, closed)
        self.ha.changed.set()

    async def doorbell_unanswered(self, key, timeout):
        """Nobody answered the ring before its timeout: it is the missed ring, which the top bars of those screens show."""
        await asyncio.sleep(timeout + doorbell.MISSED_GRACE)
        if self.doorbells.unanswered(key):
            LOG.info('Doorbell ring missed: it shows in the top bars')
            self.ha.changed.set()
            ring = self.doorbells.ring(key) or {}
            await self.doorbell_fire(doorbell.MISSED, {'camera': ring.get('camera'), 'title': ring.get('name')})

    async def doorbell_fire(self, event_type, data):
        """The app's own event of a ring (doorbell.ANSWERED, MISSED), once, for an automation that follows it."""
        try:
            await self.ha.fire(event_type, data)
        except Exception as error:
            LOG.warning('%s was not fired (%s)', event_type, type(error).__name__)

    def doorbell_lock_state(self, door):
        """The state of a ring's lock as Home Assistant has it, '' without one."""
        lock = (door or {}).get('lock')
        return str((self.ha.states.get(lock) or {}).get('state') or '') if lock else ''

    def doorbell_view_screens(self, key):
        """The screens whose view of ring `key` still shows."""
        nodes = set(self.doorbells.showing(key))
        return [screen for screen in self.doorbell_screens() if screen.get('node') in nodes]

    async def doorbell_follow_lock(self, key):
        """While ring `key` shows on a screen, every new state of its lock goes to those screens' door key."""
        ring = self.doorbells.ring(key)
        changes = getattr(self.ha, 'state_events', None)
        if ring is None or ring.get('following') or changes is None:
            return
        lock, sent = ring['door']['lock'], self.doorbell_lock_state(ring['door'])
        ring['following'] = True
        wake = asyncio.Event()
        changes.listeners[wake] = frozenset({lock})
        try:
            while self.doorbells.showing(key):
                try:
                    await asyncio.wait_for(wake.wait(), 5)
                except asyncio.TimeoutError:
                    continue
                wake.clear()
                state = self.doorbell_lock_state(ring['door'])
                if state != sent:
                    sent = state
                    await self.doorbell_send(self.doorbell_view_screens(key), self.doorbells.door_message(key, state))
        finally:
            changes.listeners.pop(wake, None)
            ring['following'] = False

    async def doorbell_open_door(self, key, node):
        """A second tap on the door key of ring `key` on screen `node`: the ring's lock unlocks, or its action runs, once."""
        door = self.doorbells.door_press(key, node)
        if door is None:
            LOG.warning('Doorbell door from %s: no door of a ring that shows there, nothing performed', node)
            return
        action, fields = ('lock.unlock', {'entity_id': door['lock']}) if door.get('lock') else (door['action'], door['data'])
        try:
            await self.ha.call(action, fields)
            LOG.info('Doorbell door on %s: %s performed', node, action)
        except Exception as error:
            LOG.warning('Doorbell door on %s: %s failed (%s)', node, action, type(error).__name__)

    async def doorbell_report(self, data):
        """A screen says how a ring ended there (esphome.screen_doorbell): answered or closed closes it on the others,
        seen takes a missed ring out of the top bars, door opens the ring's door."""
        if not isinstance(data, dict):
            return
        action, key, node = data.get('action'), data.get('key'), data.get('screen')
        if action == doorbell.DOOR and isinstance(key, str):
            await self.doorbell_open_door(key, node)
            return
        if action in ('closed', 'missed') and isinstance(key, str):
            self.doorbells.gone(key, [node])
            await self.call_door([node], False)
        if action in doorbell.ANSWERS and isinstance(key, str):
            had_missed = self.doorbells.missed is not None
            first = not (self.doorbells.ring(key) or {'answered': True})['answered']
            views, alerts = self.doorbells.answered(key)
            if first:
                ring = self.doorbells.ring(key)
                await self.doorbell_fire(doorbell.ANSWERED, {'camera': ring['camera'], 'title': ring['name'], 'screen': node})
            others = [screen['id'] for screen in self.screens() if screen['id'] in set(views) and screen.get('node') != node]
            if others or alerts:
                closed = await self.doorbell_close(key, others, alerts)
                LOG.info('Doorbell ring %s on %s: closed on %d other screens', action, node, closed)
            if had_missed and self.doorbells.missed is None:
                self.ha.changed.set()
        elif action == 'seen':
            # The missed ring opened again from the top bar: its door key gets its lock's state and follows it again.
            if isinstance(key, str) and (self.doorbells.ring(key) or {}).get('door'):
                self.doorbells.back(key, node)
                ring = self.doorbells.ring(key)
                if ring['door'].get('lock'):
                    await self.doorbell_send(self.doorbell_view_screens(key), self.doorbells.door_message(key, self.doorbell_lock_state(ring['door'])))
                    asyncio.ensure_future(self.doorbell_follow_lock(key))
            if self.doorbells.seen():
                self.ha.changed.set()

    async def doorbell_loop(self):
        """Rings and the screens' reports of them, in arrival order."""
        queue = getattr(self.ha, 'doorbell_events', None)
        while queue is not None:
            kind, data = await queue.get()
            try:
                handler = {doorbell.SHOW: self.doorbell_show, doorbell.DISMISS: self.doorbell_dismiss}.get(kind, self.doorbell_report)
                await handler(data)
            except Exception as error:
                LOG.warning('Doorbell %s failed (%s)', kind, type(error).__name__)
