"""The tools that put an alert on the glass and take it away (docs/MCP.md). It is the app's own alert, through its own way
(Manager.broadcast), with its limits. An alert blinks and may make a sound, so this server sends a few a minute and no more."""
import time

from core.alerts import ALERT_MAX_TIMEOUT
from mcp_server.presses import check_action, press_words
from mcp_server.tiles import Writer
from mcp_server.tool import Answer, Refused, Tool, flag, number, several, text, thing

SHOW, DISMISS = 'esp_screens_show_alert', 'esp_screens_dismiss_alert'
MOST, WITHIN = 6, 60
STAYS = 60
PRESS = thing('What the button does: {"action": "domain.action", "data": {"entity_id": "..."}}.', ('action',), action=text('An action of Home Assistant.'), data=thing('Its fields, the entity included.'))
SCREENS = several('The screens, by name or room. Left out: every screen.', text('A screen.'))


class Alerts(Writer):
    def __init__(self, home, clock=time.monotonic):
        super().__init__(home)
        self.clock, self.sent = clock, []

    def tools(self):
        return [
            Tool('send_alert', 'Show an alert', f'Show a card over whatever a screen shows, now. It wakes the screen and may make a sound, so only when the person asked for it. It goes away '
                 f'after {STAYS} seconds unless `timeout` says otherwise. For an alert that comes by itself (somebody at the door), make an automation in Home Assistant (guide topic "alerts").',
                 self.send, {'screens': SCREENS, 'title': text('The title, one line.'), 'text': text('The words under it.'), 'icon': text('An icon by its name (find_icons).'),
                             'color': text('A colour by its name, such as red, orange, green or blue, or #RRGGBB.'), 'timeout': number('Seconds it stays; 0: until somebody presses.', 0, ALERT_MAX_TIMEOUT),
                             'flash': flag('true: the backlight blinks.'), 'sound': text('A sound of the app by its name; "none" for silence.'),
                             'camera': text('A camera or image entity whose picture is on the card.'), 'button': text('The words on the button; left out, none.'), 'on_press': PRESS,
                             'button2': text('The words on a second button.'), 'on_press2': PRESS}, ('title',)),
            Tool('dismiss_alert', 'Take an alert away', 'Close the alert that a screen shows.', self.dismiss, {'screens': SCREENS}, again=True),
        ]

    def names(self, screens):
        """The screens as the app's alert names them, each checked first."""
        return [self.home.screen(name)['node'] or name for name in screens or ()]

    def pace(self):
        now = self.clock()
        self.sent = [at for at in self.sent if now - at < WITHIN]
        if len(self.sent) >= MOST:
            raise Refused(f'{MOST} alerts went out in the last minute. Wait a moment before the next one.')
        self.sent.append(now)

    async def send(self, title, screens=None, text='', icon='', color='', timeout=STAYS, flash=False, sound=None, camera=None, button='', on_press=None, button2='', on_press2=None):
        data = {'title': title, 'subtitle': text, 'icon': icon.removeprefix('mdi:'), 'color': color, 'button_text': button, 'timeout': timeout, 'flash': flash}
        does = {}
        if screens:
            data['screen'] = self.names(screens)
        if camera:
            data['camera'] = self.home.entity(camera)
        if sound:
            data['sound'] = sound
        if button2:
            data['button2_text'] = button2
        for words, press, prefix, name in ((button, on_press, '', 'button'), (button2, on_press2, 'button2_', 'button2')):
            if not press:
                continue
            if not words:
                raise Refused(f'Give the words on the {name} too.')
            target = (press.get('data') or {}).get('entity_id')
            for entity in target if isinstance(target, list) else [target]:
                check_action(self.ha, press['action'], press.get('data'), entity, f'The action of the {name}')
            data |= {f'{prefix}action': press['action'], f'{prefix}data': press.get('data') or {}}
            does[name] = press_words(press, {})
        self.pace()
        return self.told(await self.manager.broadcast(SHOW, data), 'Shown on', does)

    async def dismiss(self, screens=None):
        return self.told(await self.manager.broadcast(DISMISS, {'screen': self.names(screens)} if screens else {}), 'Closed on', {})

    def told(self, outcome, word, does):
        count = outcome.get('sent') or 0
        missed = (outcome.get('skipped') or 0) + (outcome.get('failed') or 0)
        if not count:
            raise Refused('No screen took it: they are offline, or their firmware is too old for alerts (list_screens shows both).')
        return Answer(f'{word} {count} screen{"" if count == 1 else "s"}' + (f'; {missed} did not take it, offline perhaps' if missed else '') + '.', {
            **({'left_out': outcome['unusable']} if outcome.get('unusable') else {}), **({'does': does} if does else {})})
