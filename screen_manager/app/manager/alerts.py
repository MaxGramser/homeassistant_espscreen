"""An alert on one screen or on all of them, its picture, its sound and what it came to (docs/ALERTS.md)."""
import asyncio
import logging
import secrets
import time

import alarm_screens
import alert_pile
import calls
import picture_links
import picture_question
import screen_files
import sounds
from core import ALERT_EVENT, alert_targets
from i18n import t
from manager.alert_round import AlertRound

LOG = logging.getLogger('screen_manager')


class Alerts:
    def boot_alerts(self):
        # What the screens do when an alarm goes off (Events, Alarm; docs/ALARM_PANEL.md): set once per alarm.
        self.alarm_screens = alarm_screens.AlarmScreens(self.path.parent)
        # The files screens download from the camera port (docs/SCREEN_FILES.md), and the sounds among them (docs/SOUNDS.md).
        self.files = screen_files.ScreenFiles(self.path.parent)
        self.sounds = sounds.Sounds(self.path.parent, self.files)
        self.ha.on_alarm = self.alarm_now
        self.alert_cameras = {}
        # The actions behind the buttons of the alerts on each screen (app 0.2.91), by its node (alert_pile.py).
        self.alert_actions = alert_pile.Actions()

    async def alert_images(self, camera, screens):
        """The picture of an alert's camera at that moment, on every screen that draws it."""
        self.alert_cameras[camera] = time.monotonic()
        for old in [entity for entity, moment in self.alert_cameras.items() if time.monotonic() - moment > picture_links.STILL_SECONDS]:
            del self.alert_cameras[old]
        # One snapshot of this moment for every screen, measured once: each screen's alert card makes a frame for a
        # picture of its proportions (firmware 0.2.103+), and the picture goes out at exactly that frame's size, made
        # from the same snapshot (picture_question.alert_box). Grouped by that size, not by the board: two screens of the
        # same board hang different ways when one was built standing up. Screens whose board draws no picture at all
        # fall out here, as they always did.
        drawn = [screen for screen in screens if picture_question.box(screen, 'thumb')]
        scopes = {screen['id']: self.page_scope(screen['id']) for screen in drawn}
        picture = await self.snapshots.size(camera) if drawn else None
        groups = {}
        for screen in drawn:
            # And by the address the screen fetches from: a Home Assistant on two networks has one for each (#276).
            groups.setdefault((picture_question.alert_box(screen, picture), await self.link_base(screen)), []).append(screen)

        async def send(key, group):
            box, base = key
            # A box made for this picture's proportions is filled exactly; the 16:9 frame of older firmware gets the
            # picture fitted inside it, as before.
            exact = picture is not None and box != picture_question.box(group[0], 'thumb')
            question = picture_question.Question(
                picture_question.Owner('alert'), (picture_question.Source('camera', camera),), box,
                (picture_question.Place(0, 0, *box, fit='exact' if exact else 'shrink'),), formats=('bmp24',))
            found = await self.pictures.picture(group[0]['id'], group[0], question) if picture and base else None
            url = f'{base}/camera/{self.links.add(still=found.body)}.bmp' if found and found.state == 'ok' else ''
            if not base:
                LOG.warning('Camera images: no address for this app on the LAN; set SCREEN_CAMERA_URL')
            message = {'v': 1, 'op': 'camera', 't': 'alert', 'e': camera, 'u': url}
            results = await asyncio.gather(*(self.send_auxiliary(screen['id'], message, self.transport(screen['id'], screen), scopes.get(screen['id'], {})) for screen in group),
                                           return_exceptions=True)
            failed = sum(isinstance(result, BaseException) for result in results)
            LOG.info('Alert image of %s: %d of %d screens%s', camera, len(group) - failed, len(group), '' if url else ' (no image)')

        # Every size at once, so no screen waits for another board's picture to be made. Each reads the snapshot
        # measured above, so every screen shows the same moment.
        await asyncio.gather(*(send(key, group) for key, group in groups.items()))

    def piles_alerts(self, screen):
        """Whether a screen keeps several alerts and takes the op `alert` (alert_pile.py): its hello said so."""
        sender = self.page_senders.get(screen['id'])
        return alert_pile.FEATURE in (getattr(sender, 'features', ()) or ()) and bool(self.transport(screen['id'], screen))

    async def auxiliary_to(self, screens, message):
        """`message` to each of `screens` at once, each in the scope of its own page: what each came to, an error too."""
        scopes = [self.page_scope(screen['id']) for screen in screens]
        return await asyncio.gather(*(self.send_auxiliary(screen['id'], message, self.transport(screen['id'], screen), scope)
                                      for screen, scope in zip(screens, scopes)), return_exceptions=True)

    async def alert_says(self, screens, message):
        """`message` (alert_pile.message) to each of `screens`: the screens that did not take it."""
        results = await self.auxiliary_to(screens, message)
        return [screen for screen, result in zip(screens, results) if result is not True]

    async def broadcast(self, event_type, data, sound_kind='alert', ring=False):
        """An alert event for every screen, or for the screens its `screen` names (app 0.2.133): the matching action on each
        screen that can show it, all at once. A screen that plays sounds as files hears the sound chosen for `sound_kind`
        with it (docs/SOUNDS.md): an alert's, a doorbell's chime for a ring shown as an alert, none for None. `ring`: the
        alert stands for a doorbell's ring, or the dismissal is about that one (alert_pile.py)."""
        return await AlertRound(self, event_type, data, ring).go(sound_kind)

    async def sound_test(self, kind, screen_id):
        """A screen plays its sound of `kind` now, as it would for real (docs/SOUNDS.md, "Volume"): a call's ring as a ring
        of a few seconds at the volume a ring stands at, nobody on the other end; a chime or an alert's sound once.
        ValueError: 'unknown', 'none' (it plays no sound), 'older' (its firmware takes no sounds as files), 'busy'."""
        screen = next((s for s in self.screens() if s.get('id') == screen_id), None)
        if kind not in sounds.KINDS or screen is None:
            raise ValueError('unknown')
        if self.sounds.sound_of(kind, screen_id) == sounds.NONE:
            raise ValueError('none')
        transport, scope = self.transport(screen['id'], screen), self.page_scope(screen['id'])
        if kind == 'call':
            node = screen.get('node')
            if not node or node not in self.call_screens():
                raise ValueError('older')
            if self.calls.of(node):
                raise ValueError('busy')
            base = await self.link_base(screen)
            if not base:
                raise ValueError('older')
            key = 'test' + secrets.token_hex(2)
            ring = {'v': 1, 'op': 'call', 'k': key, 's': calls.RING, 'n': t('addon.sounds.test')[:60], 'vd': 0,
                    'rt': self.sounds.link('call', base, screen_id)}
            await self.send_auxiliary(screen['id'], ring, transport, scope)

            async def end():
                await asyncio.sleep(sounds.TEST_RING_SECONDS)
                await self.send_auxiliary(screen['id'], {'v': 1, 'op': 'call', 'k': key, 's': calls.END, 'n': ring['n'], 'vd': 0, 'w': calls.HUNG_UP},
                                          self.transport(screen['id'], screen), self.page_scope(screen['id']))
            asyncio.ensure_future(end())
            return
        link = await self.sound_link(kind, screen)
        if not link:
            raise ValueError('older')
        await self.send_auxiliary(screen['id'], sounds.sound_message(link), transport, scope)

    async def alert_sounds(self, kind, screens):
        """The sound of `kind` on each screen that shows an alert and plays sounds as files (the op `sound`)."""
        links = await asyncio.gather(*(self.sound_link(kind, screen) for screen in screens))
        await asyncio.gather(*(self.send_auxiliary(screen['id'], sounds.sound_message(link), self.transport(screen['id'], screen), self.page_scope(screen['id']))
                               for screen, link in zip(screens, links) if link and link != sounds.NONE), return_exceptions=True)

    async def alert_loop(self):
        """Alert events for every screen, in arrival order and apart from the sync loop, which can be busy for a while."""
        queue = getattr(self.ha, 'broadcasts', None)
        while queue is not None:
            event_type, data = await queue.get()
            try:
                if event_type == ALERT_EVENT:
                    await self.alert_ended(data)
                else:
                    await self.broadcast(event_type, data)
            except Exception as error:
                LOG.warning('%s failed (%s)', event_type, type(error).__name__)

    async def alert_ended(self, data):
        """A screen reports how its alert ended (esphome.screen_alert). The button performs the action the alert
        came with, once for the alert however many screens showed it; any other ending forgets it on that screen."""
        node = data.get('screen') if isinstance(data, dict) else None
        pending = self.alert_actions.ends(node, str(data.get('title') or '')) if isinstance(node, str) else None
        if pending is None:
            return
        key, buttons = pending
        if data.get('action') in buttons:
            self.alert_actions.done(key)
        chosen = buttons.get(data.get('action')) if isinstance(data.get('action'), str) else None
        if not chosen:
            return
        action, fields = chosen
        which = 'Alert button' if data.get('action') == 'ok' else 'Alert second button'
        try:
            await self.ha.call(action, fields)
            LOG.info('%s on %s: %s performed', which, node, action)
        except Exception as error:
            LOG.warning('%s on %s: %s failed (%s)', which, node, action, type(error).__name__)

    def plays_sounds(self, screen):
        """Whether a screen takes the sounds of docs/SOUNDS.md as files: a speaker and the hello's `sounds`."""
        sender = self.page_senders.get(screen['id'])
        return sounds.FEATURE in (getattr(sender, 'features', None) or ()) and bool((self.caps_of_screen(screen) or {}).get('speaker'))

    async def sound_link(self, kind, screen):
        """The link of the sound `screen` plays for `kind` (sounds.link, `none` for silence), or None when the screen takes
        no sounds as files or has no address for this app."""
        if not self.plays_sounds(screen):
            return None
        base = await self.link_base(screen)
        buzzer = sounds.BUZZER_FEATURE in (getattr(self.page_senders.get(screen['id']), 'features', None) or ())
        return self.sounds.link(kind, base, screen['id'], buzzer) if base else None

    def sound_screens(self):
        """Per kind the screens that can play its sound (the editor's lists): a call's from the module call, the others
        every screen with a speaker, a doorbell's only where the module doorbell is (or the screen said nothing yet)."""
        out = {'call': [{'id': mine['screen']['id'], 'name': mine['name']} for mine in self.call_screens().values() if mine['speaks']],
               'doorbell': [], 'alert': []}
        for screen in self.screens():
            if not (self.caps_of_screen(screen) or {}).get('speaker'):
                continue
            row = {'id': screen['id'], 'name': self.labels.get(screen.get('device_id')) or screen.get('name') or screen['id']}
            features = getattr(self.page_senders.get(screen['id']), 'features', None)
            out['alert'].append(row)
            if features is None or 'doorbell' in features:
                out['doorbell'].append(row)
        return {kind: sorted(rows, key=lambda row: str(row['name']).lower()) for kind, rows in out.items()}

    def alert_target(self, inbox):
        """The one screen an alert is tried on, or why it cannot show one."""
        screen = self.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.unknown_screen'))
        ready, skipped = alert_targets([screen])
        if not ready:
            raise ValueError(t('addon.errors.alerts.cannot_show', name=screen['name'],
                               reason=skipped[0][1] if skipped else t('addon.errors.alerts.not_ready')))
        return ready[0]
