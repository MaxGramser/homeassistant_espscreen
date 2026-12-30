"""The tools for a screen's own: its settings, its screensaver, its name, which page is in front, and which one it is (docs/MCP.md)."""
import re

import core
import entity_settings
import i18n
import screen_saver
from core.alerts import alert_data, alert_service
from core.settings import SETTING_RULES
from i18n import screen_t
from mcp_server.tiles import Writer
from mcp_server.tool import Answer, Pace, Refused, SCREEN, Tool, text, thing, unknown

TIMES = ('night_start', 'night_end')
WORDS = {
    'standby_enabled': 'dims after the standby time', 'standby_seconds': 'seconds without a touch before standby', 'brightness': 'percent while in use',
    'standby_brightness': 'percent in standby', 'night_enabled': 'the night brightness between two times', 'night_start': 'the night starts, HH:MM', 'night_end': 'the night ends, HH:MM',
    'night_brightness': 'percent in standby at night', 'clock_24h': 'a 24-hour clock', 'home_on_standby': 'standby also goes to the first page', 'swipe_pages': 'swiping between pages',
    'rotation': 'degrees the picture is turned', 'auto_home': 'goes back to the first page by itself', 'auto_home_seconds': 'after so many seconds without a touch',
    'dark_mode': 'the dark look', 'page_buttons': 'the bar with Previous and Next; not shown while dock_standing is on',
    'dock_standing': 'the Dock with every page always at the bottom, in place of that bar; the tiles make room', 'loop_pages': 'past the last page comes the first', 'home_button': 'the key to the first page in the top bar'}


def clock(minutes):
    return f'{minutes // 60:02d}:{minutes % 60:02d}'


def settings_out(view):
    """{setting: {value, what, and what it may be}}"""
    out = {}
    for key in view['keys']:
        value, (first, low, high) = view['values'].get(key), SETTING_RULES[key]
        row = {'value': clock(value) if key in TIMES and value is not None else value, 'what': WORDS.get(key, key)}
        if key == 'rotation':
            row['one_of'] = view['rotations']
        elif key not in TIMES and not isinstance(first, bool):
            row |= {'from': low, 'to': high}
        if key in view['unavailable']:
            row['unavailable'] = True
        out[key] = row
    return out


def setting_in(key, value):
    if key in TIMES and isinstance(value, str):
        found = re.fullmatch(r'([01]?\d|2[0-3]):([0-5]\d)', value.strip())
        if not found:
            raise Refused(f'{key} is a time such as 22:30.')
        return int(found[1]) * 60 + int(found[2])
    first = SETTING_RULES[key][0]
    if isinstance(first, bool) and isinstance(value, str) and value.lower() in ('true', 'false', 'on', 'off'):
        return value.lower() in ('true', 'on')
    return int(value) if not isinstance(first, bool) and isinstance(value, str) and value.strip().isdigit() else value


def saver_out(choice):
    return {key: value for key, value in choice.items() if value != screen_saver.DEFAULT.get(key) or key in ('show', 'face', 'weather')}


def saver_values():
    """What every part of a screensaver may be."""
    return {'show': 'true or false', 'order': f'the steps in their order, of {", ".join(screen_saver.KINDS)}: the first that has something to show is shown',
            'off': 'steps that are left out', 'face': list(screen_saver.FACES), 'look': list(screen_saver.LOOKS), 'numerals': list(screen_saver.NUMERALS),
            'seconds': 'true or false: the seconds hand of glass, classic and bauhaus', 'library_seconds': f'true or false: seconds on {", ".join(screen_saver.LIBRARY_SECONDS)}',
            'minute_hand': 'true or false', 'sky_clock': 'true or false: the clock on face sky', 'weather': 'auto, a weather entity, or empty for none',
            'media': 'a media_player whose cover is shown while it plays', 'more': f'up to {screen_saver.MORE_PLAYERS} more players', 'camera': 'a camera or image entity',
            'items': f'up to {screen_saver.ITEMS_MAX} entities beside the time: {{"type": "entity", "entity": "sensor.x", "content": "state", "icon": "auto"}}',
            'photos': {'source': 'a media source folder of Home Assistant (media-source://...)', 'every': list(screen_saver.PHOTO_EVERY), 'order': list(screen_saver.PHOTO_ORDERS),
                       'fit': list(screen_saver.PHOTO_FITS), 'motion': list(screen_saver.PHOTO_MOTIONS)}}


class Screen(Writer):
    def __init__(self, home):
        super().__init__(home)
        self.pace = Pace()

    def tools(self):
        return [
            Tool('change_settings', 'Change the settings of a screen', 'Change settings of a screen: brightness, standby, night hours, dark mode, how pages turn, and the extras of its '
                 'board. read_settings names them all with what they may be. They work at once.', self.settings,
                 {'screen': SCREEN, 'settings': thing('The settings that change, such as {"dark_mode": true, "night_start": "22:00"}.'),
                  'extras': thing('Extras of the board that change, by their key.')}, again=True),
            Tool('set_screensaver', 'Set the screensaver', 'What a screen shows while it rests: a clock face, the weather, photos, the cover of what plays, or a camera. What you leave out stays. '
                 'read_settings lists what each part may be.', self.saver,
                 {'screen': SCREEN, 'screensaver': thing('The parts that change, such as {"show": true, "face": "flip"}.'.replace('flip', 'glass'))}, ('screensaver',), again=True),
            Tool('rename_screen', 'Rename a screen', 'Give a screen another name in Tessera. Home Assistant keeps its own; an empty name goes back to that.', self.rename,
                 {'screen': SCREEN, 'name': text('The new name, 40 characters at most.')}, ('name',), again=True),
            Tool('show_page', 'Show a page now', 'Put one page in front on the screen, as if somebody went to it. It wakes the screen. Nothing is saved.', self.show,
                 {'screen': SCREEN, 'page': text('The page: its id, title or number.')}, ('page',), again=True),
            Tool('identify_screen', 'Find out which screen it is', 'The screen blinks and shows its name for a few seconds.', self.identify, {'screen': SCREEN}, again=True),
        ]

    async def settings(self, screen=None, settings=None, extras=None):
        found = self.home.screen(screen)
        if not settings and not extras:
            raise Refused('Name at least one setting (read_settings lists them).')
        view = self.manager.settings_view(found)
        for key in settings or {}:
            if key not in view['keys']:
                raise unknown('setting', key, view['keys'], ' on this screen')
        rows = {row['key']: row for row in entity_settings.extras_for(self.manager, self.home.inbox(found), 'en')} if extras else {}
        for key in extras or {}:
            row = rows.get(key)
            if row is None:
                raise unknown('extra', key, rows, ' on this screen')
            if row.get('password') or row['kind'] == 'button':
                raise Refused(f'{key} is set in the Tessera app itself.')
            if not row['available']:
                raise Refused(f'{key} cannot be changed now; is the screen online?')
        before = {key: settings_out(view)[key]['value'] for key in settings or {}}
        before_extras = {key: rows[key].get('value') for key in extras or {}}
        if settings:
            view = await self.manager.change_settings(self.home.inbox(found), {key: setting_in(key, value) for key, value in settings.items()})
        for key, value in (extras or {}).items():
            await entity_settings.set_extra(self.manager, self.home.inbox(found), rows[key]['entity'], value)
        changed = [*(settings or {}), *(extras or {})]
        # Home Assistant tells of the new values a moment later; what was asked is what is said.
        return Answer(f'Set {len(changed)} setting{"" if len(changed) == 1 else "s"}.', {'screen': self.home.name(found), 'changed': {**(settings or {}), **(extras or {})},
            'before': {**({'settings': before} if before else {}), **({'extras': before_extras} if before_extras else {})}})

    async def saver(self, screensaver, screen=None):
        found = self.home.screen(screen)
        if not found.get('device_id'):
            raise Refused('Home Assistant does not know this screen as a device yet.')
        for key in screensaver:
            if key not in screen_saver.DEFAULT:
                raise unknown('part of a screensaver', key, screen_saver.DEFAULT)
        now = self.manager.savers.get(found['device_id'])
        wanted = {**now, **screensaver}
        if isinstance(screensaver.get('photos'), dict):
            wanted['photos'] = {**now['photos'], **screensaver['photos']}
        for entity in [wanted['media'], wanted['camera'], *(wanted['more'] if isinstance(wanted['more'], list) else []), '' if wanted['weather'] == 'auto' else wanted['weather']]:
            if entity:
                self.home.entity(entity)
        try:
            choice = self.manager.savers.set(found['device_id'], wanted)
        except ValueError as error:
            part = str(error).replace('screensaver', '').strip()
            raise Refused(f'The screensaver was not changed: {part or "a part of it"} is not something it takes. read_settings lists what each part may be.') from None
        self.ha.changed.set()
        self.manager.notify()
        return Answer(f'Set the screensaver. {self.home.on_glass(found)}', {'screen': self.home.name(found), 'screensaver': saver_out(choice), 'before': {key: now[key] for key in screensaver}})

    async def rename(self, name, screen=None):
        found = self.home.screen(screen)
        if not found.get('device_id'):
            raise Refused('Home Assistant does not know this screen as a device yet.')
        before = self.home.name(found)
        self.manager.labels.set(found['device_id'], name)
        self.manager.notify()
        return Answer('Renamed the screen.', {'screen': self.home.name(found), 'before': before})

    def reachable(self, screen):
        """The screen, when it can be told something now."""
        return self.manager.alert_target(self.home.inbox(screen))

    async def show(self, page, screen=None):
        found = self.home.screen(screen)
        draft = self.home.draft(found)
        there = draft.page(page)
        ready = self.reachable(found)
        await self.ha.call(alert_service(ready['node'], 'show_page'), {'page': there['id']})
        return Answer(f'The screen shows page {draft.pages.index(there) + 1}.', {'screen': self.home.name(found), 'page': there['id']})

    async def identify(self, screen=None):
        found = self.home.screen(screen)
        ready = self.reachable(found)
        self.pace.take('of these')
        token = i18n.SCREEN.set(i18n.screen_context(ready))
        try:
            data, _ = alert_data({'title': screen_t('addon.screen.identify.title', name=self.home.name(found)), 'subtitle': screen_t('addon.screen.identify.subtitle'),
                                  'icon': 'bell-ring', 'color': 'blue', 'button_text': screen_t('screen.alert.ok'), 'timeout': 8, 'flash': True})
        finally:
            i18n.SCREEN.reset(token)
        await self.ha.call(alert_service(ready['node']), data)
        return Answer('The screen blinks and shows its name.', {'screen': self.home.name(found)})


assert set(WORDS) >= set(SETTING_RULES) - {'show_clock'} and core
