"""One alert event on its way to the screens (docs/ALERTS.md): read, the screens it is for chosen, shown or taken away on
each of them at once, and then what follows a shown alert: the actions behind its buttons, its picture and its sound.
manager/alerts.py starts one per event. tests/test_alert_broadcast.py and tests/test_alert_pile.py."""
import asyncio
import logging
import secrets

import alert_pile
import picture_question
from core import (alert_action, alert_camera, alert_choice, ALERT_CHOICE_ACTION, ALERT_CHOICE_MIN_FIRMWARE, alert_data,
    alert_screen_choice, alert_screen_names, alert_service, alert_targets, BROADCAST_DISMISS, BROADCAST_EVENTS,
    BROADCAST_SHOW, choice_service, parse_firmware, screen_firmware)

LOG = logging.getLogger('screen_manager')


class AlertRound:
    def __init__(self, manager, event_type, data, ring=False):
        self.manager, self.event_type = manager, event_type
        self.data, self.ring = data, ring   # the alert stands for a doorbell's ring
        self.shows, self.dismisses = event_type == BROADCAST_SHOW, event_type == BROADCAST_DISMISS
        self.action = BROADCAST_EVENTS[event_type]
        self.title = str(data.get('title') or '') if isinstance(data, dict) else ''
        self.read()

    def read(self):
        """The event's fields; what cannot be used is left empty and named in the log."""
        self.fields, unusable = alert_data(self.data) if self.action == 'show_alert' else ({}, [])
        self.camera, self.button, self.button2, self.choice = '', None, None, {}
        if self.shows:
            self.camera, camera_usable = alert_camera(self.data)
            self.button, button_usable = alert_action(self.data)
            # The second button and the buttons' colours (firmware 0.3.3+) and what the second button does (app 0.3.8).
            self.choice, bad = alert_choice(self.data)
            self.button2, button2_usable = alert_action(self.data, 'button2_action', 'button2_data')
            unusable += [*([] if camera_usable else ['camera']), *([] if button_usable else ['action']), *bad,
                         *([] if button2_usable else ['button2_action'])]
            if self.button2 and not self.choice.get('button2_text'):
                LOG.warning('%s: button2_action without button2_text, no second button', self.event_type)
                self.button2 = None
        if unusable:
            LOG.warning('%s: unusable %s left empty', self.event_type, ', '.join(unusable))

    async def go(self, sound_kind):
        if not self.choose():
            return self.outcome()
        await self.announce_picture()
        await self.name_in_pile()
        await self.call()
        self.keep_actions()
        seen = [screen for screen in self.viewers if screen in self.shown]
        if seen:
            await self.manager.alert_images(self.camera, seen)
        if self.shows and sound_kind and self.data.get('sound') is not False:
            await self.manager.alert_sounds(sound_kind, self.shown)
        return self.outcome()

    def choose(self):
        """The screens it is for: all of them, or the ones the event's `screen` names (app 0.2.133). A name that matches
        nothing, or a field that is no name at all, sends nothing: an alert meant for the hall never lands on every screen
        instead. False where there is none."""
        self.ready, self.skipped, self.failed, self.unknown, self.names = [], [], [], None, None
        paired = self.manager.screens()
        screens = paired
        wanted, usable = alert_screen_names(self.data)
        if not usable:
            LOG.warning('%s: unusable screen, sent to no screen', self.event_type)
            self.unknown = []
            return False
        if wanted:
            screens, self.unknown = alert_screen_choice(paired, wanted)
            self.names = ', '.join(wanted)
            if self.unknown:
                known = ', '.join(sorted(filter(None, (screen.get('node') for screen in paired)))) or 'none paired'
                LOG.warning('%s: no screen called %s (screens: %s)', self.event_type, ', '.join(self.unknown), known)
            if not screens:
                return False
        self.ready, self.skipped = alert_targets(screens)
        self.viewers = [screen for screen in self.ready if self.camera and picture_question.draws_pictures(screen)
                        and self.manager.transport(screen['id'], screen)]
        self.piles = [screen for screen in self.ready if self.manager.piles_alerts(screen)]
        self.chooses = self.with_a_choice()
        return True

    def with_a_choice(self):
        """The nodes that draw an alert with a choice: it goes to them as show_alert_choice, and as show_alert, with one
        button, to an older one, which the log names."""
        if not self.choice:
            return set()
        least = parse_firmware(ALERT_CHOICE_MIN_FIRMWARE)
        chooses = {screen['node'] for screen in self.ready if (screen_firmware(screen) or (0, 0, 0)) >= least}
        older = [screen['name'] for screen in self.ready if screen['node'] not in chooses]
        if older:
            LOG.warning('%s: %s show one button (the second button needs firmware %s)', self.event_type, ', '.join(older),
                        ALERT_CHOICE_MIN_FIRMWARE)
        return chooses

    async def announce_picture(self):
        """A screen that draws the image hears about it before the alert, so the card opens with room for it."""
        pending = {'v': 1, 'op': 'camera', 't': 'alert', 'e': self.camera, 'u': ''}
        await self.manager.auxiliary_to(self.viewers, pending)

    async def name_in_pile(self):
        """A screen that keeps several alerts hears which one is meant: a ring before it comes, and a title or a ring to
        end. One that ended it that way needs no action besides."""
        self.said = []
        if self.piles and self.shows and self.ring:
            await self.manager.alert_says(self.piles, alert_pile.message('ring', self.fields['title']))
        elif self.piles and self.dismisses and (self.ring or self.title):
            missed = await self.manager.alert_says(self.piles, alert_pile.message('unring' if self.ring else 'end', self.title))
            self.said = [screen for screen in self.piles if screen not in missed]

    async def call(self):
        called = [screen for screen in self.ready if screen not in self.said]
        results = await asyncio.gather(*(self.manager.ha.call(*self.call_for(screen)) for screen in called), return_exceptions=True)
        ended = list(zip(called, results))
        self.failed = [(screen, type(result).__name__) for screen, result in ended if isinstance(result, BaseException)]
        self.shown = [screen for screen, result in ended if not isinstance(result, BaseException)]
        notes = [f"{screen['name']} {reason}" for screen, reason in self.skipped + self.failed]
        LOG.info('%s: %d of %d screens%s%s', self.event_type, len(self.ready) - len(self.failed), len(self.ready) + len(self.skipped),
                 f' for {self.names}' if self.names else '', f" (not: {'; '.join(notes)})" if notes else '')

    def call_for(self, screen):
        if screen['node'] in self.chooses:
            return alert_service(screen['node'], ALERT_CHOICE_ACTION), choice_service(self.fields, self.choice)
        return alert_service(screen['node'], self.action), self.fields

    def keep_actions(self):
        """The button's action waits on every screen that shows this alert; a dismissal forgets it everywhere. An alert that
        comes leaves the others their actions on a screen that keeps them, and takes the place of the one an older one had."""
        key = secrets.token_hex(4)
        for screen in self.ready:
            node, piles = screen['node'], screen in self.piles
            if self.dismisses:
                self.manager.alert_actions.ends(node, self.title if self.title and piles else None)
                continue
            buttons = None
            if (self.button or self.button2) and screen in self.shown:
                # Only a screen that draws the second button can press it.
                buttons = {'ok': self.button, 'button2': self.button2 if node in self.chooses else None}
            self.manager.alert_actions.stands(node, self.title, key, buttons, piles)

    def outcome(self):
        """What the app says of it, with the names that match no screen when the event named any."""
        result = {'sent': len(self.ready) - len(self.failed), 'skipped': len(self.skipped), 'failed': len(self.failed)}
        return result if self.unknown is None else {**result, 'unknown': self.unknown}
