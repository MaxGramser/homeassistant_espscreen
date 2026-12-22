"""What each screen shows in standby, and its card on the screen's own settings page (screen_saver.py,
saver_menu.py)."""
import asyncio
import json
import logging

import core
import header_bar
import i18n
import picture_question
import saver_menu
import saver_photos
import screen_saver
from core import forecast_kinds, is_paper, media_extras
from i18n import screen_t
from manager.tiles import FORECAST_SECONDS

LOG = logging.getLogger('screen_manager')


class Savers:
    def boot_savers(self):
        # What each screen shows in standby instead of its dimmed tiles (app 0.4.48, screen_saver.py), and the last message
        # each screen holds, by its session: a screen that starts a new session gets it again.
        self.savers = screen_saver.ScreenSavers(self.path.parent / 'screensavers.json')
        self.saver_sent = {}
        # The last screensaver card each screen's settings page holds (saver_menu.py), by inbox: (session, message).
        self.saver_menu_sent = {}
        self.saver_shown = {}  # the player each screen's screensaver shows, by inbox
        # The photos step (app 0.4.89, saver_photos.py): a folder of Home Assistant's media, walked per screen.
        self.photos = saver_photos.Photos(lambda kind, **data: self.ha.request(kind, **data),
                                          lambda address: self.ha.media_file(address))
        self.photos.changed = lambda: self.ha.changed.set()

    def saver_entities(self, inbox):
        """The player and camera a screen's screensaver follows (app 0.4.48)."""
        device = (self.screen(inbox) or {}).get('device_id')
        return screen_saver.entities(self.savers.get(device), self.ha.states) if device else set()

    def saver_message(self, screen, choice=None):
        """What this screen's screensaver shows now (screen_saver.message), for a board that draws pictures or not. With a
        `choice`, what it would show of that one: the editor's preview, whose firmware is this app's own and takes every
        feature, also while the screen is away."""
        previewed = choice is not None
        if not previewed:
            choice = self.savers.get(screen.get('device_id')) if screen.get('device_id') else dict(screen_saver.DEFAULT)
        pictures = bool(picture_question.box(screen, 'full'))
        # A screen whose screensaver has keys (firmware 0.33.0+) also shows a player paused a short while ago.
        sender = self.page_senders.get(screen.get('id'))
        features = screen_saver.FEATURES if previewed else getattr(sender, 'features', None) or ()
        keys = screen_saver.KEYS_FEATURE in features
        # The player it shows keeps the glass for a while after a pause (screen_saver.HELD_SECONDS).
        row = screen_saver.ITEMS_FEATURE in features
        # A player whose cover could not be fetched gives way to the next step (GitHub #229).
        broken = {entity for entity in screen_saver.players(choice) if self.snapshots.cover_broken(entity)}
        # A face other than the digital clock, for a screen whose hello says it draws them (module clock_faces).
        faces = screen_saver.FACES_FEATURE in features
        # The photos step (app 0.4.89): only for a screen whose hello names it, and only while it may show.
        photos = None
        if pictures and screen_saver.PHOTOS_FEATURE in features:
            wanted = choice.get('show') and 'photos' not in choice.get('off', ()) and choice['photos'].get('source')
            card = wanted and screen_saver.from_card(choice)
            if card:
                # The album on the card in the screen: it counts once the card is in and holds a photo.
                count = self.storage.photos_there(screen.get('id')) if screen_saver.CARD_FEATURE in features else 0
                photos = {'ready': bool(count), 'mark': 'card', 'index': 0, 'count': count, 'album': ''}
            else:
                photos = self.photos.state(screen.get('id'), choice['photos']) if wanted else {'ready': False}
            if not previewed and (not wanted or card):
                self.photos.forget(screen.get('id'))
        message = screen_saver.message(choice, self.ha.states, pictures, core.words, media_extras, self.player_ground, keys,
                                       held=self.saver_shown.get(screen.get('id'), ''), bar=self.saver_item if row else None,
                                       broken=broken, faces=faces, photos=photos, plugins=self.saver_plugins(screen, choice),
                                       paper=is_paper(screen),
                                       library=screen_saver.LIBRARY_FEATURE in features, skies=screen_saver.SKY_FEATURE in features,
                                       hourly=(self.forecasts.get((screen_saver.sky_entity(choice, self.ha.states), 'hourly')) or (0, None))[1],
                                       zone=getattr(self.ha, 'time_zone', None))
        # A plugin's face or step gets its options with the manifest's defaults, as a plugin tile does (plugin API 0.14).
        if 'pf' in message and core.plugins_enabled():
            message['pf']['o'] = self.plugins.saver_values(screen.get('id'), message['pf']['p'], message['pf']['o'])
        return message

    async def saver_forecast(self, screen):
        """The hourly forecast of the weather behind a screen's clock, refreshed as a weather tile's: it says how hard it
        rains this hour, which most integrations do not say on the entity itself."""
        device = screen.get('device_id')
        choice = self.savers.get(device) if device else {}
        entity = screen_saver.sky_entity(choice, self.ha.states) if choice.get('show') else ''
        if entity and hasattr(self.ha, 'forecast') and 'hourly' in forecast_kinds(self.ha.states[entity].get('attributes') or {}):
            await self.cached(self.forecasts, (entity, 'hourly'), FORECAST_SECONDS, lambda: self.ha.forecast(entity, 'hourly'))

    def saver_plugins(self, screen, choice):
        """The plugins' faces and steps a screen's screensaver may show (plugin API 0.14), or None for a screen without
        any: {'faces': {key: step}, 'steps': {key: what the step draws from, None while it has nothing}}."""
        return self.plugins.saver_plugins(screen, choice, self.ha.states) if core.plugins_enabled() else None

    def saver_item(self, item):
        """One of the clock's entity items as the top bar sends it (header_bar.entity_item)."""
        return header_bar.entity_item(item, self.ha.states, self.registry_index(), getattr(self.ha, 'units', {}),
                                      getattr(self.ha, 'time_zone', None), getattr(self.ha, 'state_words', None))[0]

    async def sync_saver(self, inbox, screen):
        with self.drawing(inbox, screen):
            await self._sync_saver(inbox, screen)
            await self._sync_saver_menu(inbox, screen)

    async def _sync_saver(self, inbox, screen):
        """Tell a screen that takes a screensaver (its hello lists it, firmware 0.29.0+) what it shows now, whenever that
        changes and once in every new session. A small message in the screen's session, as a camera's answer is. Only
        once the screen holds a layout: before it confirmed one (a saved layout that waits for its grid to be adapted,
        say) the screen refuses a message without a revision, and its refusal would stand in place of the real status."""
        sender = self.page_senders.get(inbox)
        if not sender or sender.protocol != 2 or not sender.confirmed \
                or screen_saver.FEATURE not in (getattr(sender, 'features', None) or ()):
            return
        await self.saver_forecast(screen)
        message = self.saver_message(screen)
        key = (sender.session, json.dumps(message, sort_keys=True))
        if self.saver_sent.get(inbox) == key:
            return
        try:
            delivered = await sender.auxiliary(message, session=sender.session, revision=sender.confirmed)
        except Exception as error:
            # Tried again on the next pass; the tiles' own delivery is no business of the screensaver. A message whose
            # answer did not come may have reached the screen all the same, so the next pass sends what is right then,
            # also when that is the word sent before it (GitHub #229): the screen keeps a word it already has.
            self.saver_sent.pop(inbox, None)
            LOG.info('Screensaver for %s not delivered (%s)', screen.get('name', inbox), type(error).__name__)
            return
        if delivered:
            self.saver_sent[inbox] = key
            self.saver_shown[inbox] = message.get('e', '') if message['k'] == 'media' else ''
            LOG.info('Screensaver on %s: %s', screen.get('name', inbox), message['k'] or 'dark')

    # ----- The screensaver on a screen's own settings page (saver_menu.py, module saver_menu) -----
    def saver_menu_screen(self, screen):
        """What a screen can show in its screensaver, for the card on its settings page: its board's pictures, the steps
        and faces its hello names, and the savers of the plugins it runs with the step each stands in for."""
        features = getattr(self.page_senders.get(screen.get('id')), 'features', None) or ()
        kinds = self.plugins.saver_kinds(screen.get('id')) if core.plugins_enabled() else {}
        return saver_menu.Screen(pictures=bool(picture_question.box(screen, 'full')),
                                 photos=screen_saver.PHOTOS_FEATURE in features,
                                 faces=screen_saver.FACES_FEATURE in features,
                                 library=screen_saver.LIBRARY_FEATURE in features, skies=screen_saver.SKY_FEATURE in features,
                                 plugins={key: kind['step'] for key, (_, kind) in kinds.items()})

    def saver_menu_message(self, screen):
        """The card for this screen in its language (saver_menu.message): the app's words for its rows and options, the
        plugins' own for their savers."""
        language = i18n.screen_language()
        names = {key: entry.text(kind['name'], language)
                 for key, (entry, kind) in (self.plugins.saver_kinds(screen.get('id')) if core.plugins_enabled() else {}).items()}
        return saver_menu.message(self.saver_choice(screen), self.saver_menu_screen(screen),
                                  lambda key: screen_t(f'addon.screen.saver.{key}'), names)

    async def _sync_saver_menu(self, inbox, screen):
        """Tell a screen whose hello says saver_menu what its settings page offers for the screensaver: whenever that
        changes (an edit in the editor, a tap on another screen of the same device, a plugin built in) and once in every
        new session, the way the screensaver itself is told (_sync_saver)."""
        sender = self.page_senders.get(inbox)
        if not sender or sender.protocol != 2 or not sender.confirmed or not screen.get('device_id') \
                or saver_menu.FEATURE not in (getattr(sender, 'features', None) or ()):
            return
        message = self.saver_menu_message(screen)
        key = (sender.session, json.dumps(message, sort_keys=True))
        if self.saver_menu_sent.get(inbox) == key:
            return
        try:
            delivered = await sender.auxiliary(message, session=sender.session, revision=sender.confirmed)
        except Exception as error:
            self.saver_menu_sent.pop(inbox, None)
            LOG.info('Screensaver card for %s not delivered (%s)', screen.get('name', inbox), type(error).__name__)
            return
        if delivered:
            self.saver_menu_sent[inbox] = key

    async def saver_menu_loop(self):
        """Take a tap on the screensaver's card of a screen's settings page (saver_menu.EVENT)."""
        while True:
            request = await self.ha.saver_menu_requests.get()
            try:
                self.answer_saver_menu(request)
            except Exception as error:   # one screen's tap never ends the app
                LOG.info('A screensaver was not changed from its screen (%s)', type(error).__name__)

    def answer_saver_menu(self, request):
        """One tap: from the screen of this inbox in the session it holds now, on a row and an option it was offered
        (saver_menu.apply). The choice is kept as the editor keeps it, every screen of the device hears it on the next
        pass, this one its next card, and the editor shows it at once."""
        if not isinstance(request, dict):
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        screen = self.screen(inbox) if isinstance(inbox, str) else None
        sender = self.page_senders.get(inbox)
        if not screen or not screen.get('device_id') or not sender or not sender.session \
                or request.get('session') != sender.session \
                or saver_menu.FEATURE not in (getattr(sender, 'features', None) or ()):
            return
        changed = saver_menu.apply(self.saver_choice(screen), self.saver_menu_screen(screen), request.get('k'), request.get('v'))
        if changed is None:
            return
        self.savers.set(screen['device_id'], changed)
        LOG.info('Screensaver of %s changed on its screen: %s', screen.get('name', inbox), request.get('k'))
        self.ha.changed.set()
        self.notify()

    def saver_choice(self, screen):
        """What a screen's screensaver shows, as chosen for its device (screen_saver)."""
        return self.savers.get(screen.get('device_id')) if (screen or {}).get('device_id') else dict(screen_saver.DEFAULT)

    def plugin_saver_kind(self, inbox, key):
        """The manifest's screensaver of a plugin key (plugin:<plugin>.<saver>) on this screen, or {}."""
        return (self.plugins.saver_kinds(inbox).get(key, (None, None))[1]) or {}

    async def photo_loop(self):
        """A pass when a screen's next photo is due (the passes otherwise follow Home Assistant's changes)."""
        while True:
            await asyncio.sleep(2)
            if self.photos.due():
                self.ha.changed.set()

    async def saver_picture(self, inbox, screen, kind):
        """The picture of the step a plugin's screensaver face draws (its address `step:`): the cover of the
        player the music step shows, or the photo of the photos step; None while there is none."""
        if kind.get('step') == 'photos':
            return self.photos.raw(inbox)
        if kind.get('step') == 'media':
            entity = self.saver_shown.get(inbox, '')
            if entity:
                return await self.snapshots.cover_raw(entity)
        return None
