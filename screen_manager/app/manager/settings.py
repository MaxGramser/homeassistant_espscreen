"""The settings of each screen and of all of them: read from and written to the entities the screens own
(docs/SETTINGS.md), the language and the region, and the time they show."""
import asyncio
import logging
import time

from aiohttp import ClientError
import yaml

import claude_skill
import core
import debug_sensors
import screen_link
import screen_video
from core import (calibrate_entity, can_standby, dimmable, HOME_SETTINGS, is_paper, PAPER_KEYS, ROTATION_MIN_FIRMWARE, setting_action,
    SETTING_ENTITIES, setting_entities, setting_from_state, SETTING_RULES, STANDBY_KEYS, validate_layout,
    validate_settings, version_text)
from home_assistant.answers import Refused
from i18n import Region, screen_t, t
from layout_migrations import migrate_legacy
from page_layout import FORMAT as PAGE_FORMAT, LayoutError, screen_grid_of_record

LOG = logging.getLogger('screen_manager')


class Settings:
    def boot_settings(self):
        # Settings -> Language & region (app 0.2.90): the language, clock and numbers of every screen.
        self.region = Region(self.path.parent / 'language.json', ha_language=lambda: getattr(self.ha, 'ha_language', None))
        self.ha.language_of = self.region.language
        self.firmware.language = self.region.language
        self.ha.on_config = self.language_changed
        self.ha.on_time_zone = self.time_zone_changed
        self._clock_resync = None
        self.set_screens()
        self.skill_dir = claude_skill.skill_dir()
        # Video in Home Assistant (Settings): the tessera_video integration, installed only on request (screen_video.py).
        self.videos = screen_video.Videos(screen_video.target())
        # A screen's measuring sensors, on in Home Assistant while its Debug mode is on (debug_sensors.py).
        self.debug_sensors = debug_sensors.DebugSensors(self.path.parent / 'debug-sensors.json')
        # How good each screen's Wi-Fi is, for the editor (screen_link.py).
        self.screen_links = screen_link.ScreenLinks()
        # Screens that own their settings (firmware 0.2.49+): {device_id: {key: entity_id}}, per registry.
        self._settings_source, self._settings_index, self._settings_key = None, {}, None
        # Screens whose panel is one you calibrate (app 0.2.117): {device_id: entity_id of Calibrate touch}.
        self._calibrate_index = {}

    def resolve_clock_pin(self):
        """The pinned 24 hours of an app from before Language & region become 12 when every screen's own "24-hour clock"
        switch (firmware before 0.2.76) was off; they stay 24 when one was on or none is left. Waits while a switch has no
        state yet (a screen restarts). True when the clock changed."""
        if not self.region.pinned or not self.ha.online or not getattr(self.ha, 'registry', None):
            return False
        switches = [item['entity_id'] for item in self.ha.registry if item.get('platform') == 'esphome'
                    and item.get('original_name') == '24-hour clock' and not item.get('disabled_by')]
        states = [self.ha.states.get(entity, {}).get('state') for entity in switches]
        if any(state not in ('on', 'off') for state in states):
            return False
        self.region.pinned = False
        twelve = bool(states) and all(state == 'off' for state in states)
        if twelve:
            self.region.clock = '12'
        self.region.save()
        return twelve

    def video_status(self):
        """Settings, Video in Home Assistant: the integration's copy in Home Assistant's folder, whether Home Assistant
        runs it, and the screens with the video."""
        wanted, _ = screen_video.video_screens(self.plugins, self.screens()) if core.plugins_enabled() else ({}, set())
        return {**screen_video.status(self.videos.directory), 'loaded': self.videos.loaded,
                'screens': sorted(wanted.values()), 'entries': self.videos.entries}

    async def video_loop(self):
        """An entry of tessera_video for each screen with the video, once Home Assistant runs the integration."""
        while True:
            await asyncio.sleep(screen_video.INTERVAL)
            if not self.ha.online or not self.ha.registry or not core.plugins_enabled():
                continue
            try:
                await self.videos.sync(self.ha, *screen_video.video_screens(self.plugins, self.screens()))
            except (ClientError, ConnectionError, TimeoutError, OSError, ValueError, Refused) as error:
                LOG.debug('Video in Home Assistant waits (%s)', type(error).__name__)
            except Exception:   # a slip in one round never ends the app
                LOG.exception('Video in Home Assistant failed this round')

    async def debug_sensor_loop(self):
        """A screen's measuring sensors follow its Debug mode in Home Assistant (debug_sensors.py)."""
        while True:
            await asyncio.sleep(debug_sensors.INTERVAL)
            if not self.ha.online or not self.ha.registry:
                continue
            try:
                await self.debug_sensors.run(self.ha, {s['device_id'] for s in self.screens() if s.get('device_id')})
            except (ClientError, ConnectionError, TimeoutError, OSError, ValueError, Refused) as error:
                LOG.debug('The sensors of Debug mode wait (%s)', type(error).__name__)
            except Exception:   # a slip in one round never ends the app
                LOG.exception('The sensors of Debug mode failed this round')

    async def screen_link_loop(self):
        """How good each screen's Wi-Fi is, from its own sensors in Home Assistant (screen_link.py)."""
        while True:
            await asyncio.sleep(screen_link.INTERVAL)
            if not self.ha.online or not self.ha.registry:
                self.screen_links.pause()
                continue
            try:
                self.screen_links.look(time.time(), self.screens(), self.ha.registry, self.ha.states)
            except Exception:   # a slip in one round never ends the app
                LOG.exception('Looking at the screens\' Wi-Fi failed this round')

    # ----- Screen settings: owned by the screen (firmware 0.2.49+), else stored with the layout -----
    def setting_index(self):
        """{device_id: {key: entity_id}} for every screen that owns its settings; rebuilt per registry.

        The same walk indexes each device's Calibrate touch button (app 0.2.117), because both answer the same
        question from the same place: what this screen's device actually offers in Home Assistant."""
        registry = getattr(self.ha, 'registry', [])
        if self._settings_source is not registry:
            by_device = {}
            for item in registry:
                if item.get('platform') == 'esphome' and item.get('device_id'):
                    by_device.setdefault(item['device_id'], []).append(item)
            index, calibrate = {}, {}
            for device, items in by_device.items():
                entities = setting_entities(items)
                if entities is not None:
                    index[device] = entities
                button = calibrate_entity(items)
                if button:
                    calibrate[device] = button
            self._settings_source, self._settings_index, self._calibrate_index = registry, index, calibrate
        return self._settings_index

    def setting_entities(self, screen):
        """{key: entity_id} when this screen owns its settings, else None (they travel in the layout message)."""
        device = (screen or {}).get('device_id')
        return self.setting_index().get(device) if device else None

    def calibrate_button(self, screen):
        """This screen's Calibrate touch button, or None when its panel has no calibration wizard."""
        device = (screen or {}).get('device_id')
        self.setting_index()  # the same walk fills the calibrate index
        return self._calibrate_index.get(device) if device else None

    def settings_view(self, screen):
        """What the editor shows under Screen settings.

        `owner` is 'screen' when the screen's own entities hold the settings, else 'layout'. `keys` are the
        settings this screen has, `unavailable` the ones Home Assistant cannot read or change right now (the
        screen is offline, or the entity is disabled); their value is None, not a default that could differ
        from what the screen has."""
        inbox = self.aliases.get(screen['id'], screen['id'])
        turns = self.turns(screen)
        # A backlight without levels (app 0.2.105): the normal brightness is not a setting there, and the two that
        # are left mean lit or dark. `switches` names them so the panel draws the switch the screen draws.
        dims = dimmable(screen)
        switches = [] if dims else ['standby_brightness', 'night_brightness']
        # A screen that cannot go dark (app 0.2.106) has no standby and no night: those settings are not there, on
        # the screen, in Home Assistant or here, and the editor drops a group that has no rows left.
        dark = can_standby(screen)
        # A glass of ink (docs/PAPER.md) has no light: no brightness and no night, here as on the screen.
        inked = is_paper(screen)
        # Whether this screen's panel is one you calibrate (app 0.2.117): it has the button the screen's own settings
        # page has the row for, and pressing it starts the same wizard. Home Assistant says so, so a board that gets
        # the wizard later needs nothing here.
        calibrate = bool(self.calibrate_button(screen))
        keys = [key for key in HOME_SETTINGS if key != 'show_clock' and (key != 'rotation' or turns)
                and (dims or key != 'brightness') and (dark or key not in STANDBY_KEYS)
                and (not inked or key not in PAPER_KEYS)]
        entities = self.setting_entities(screen)
        if entities is None:
            try:
                values = validate_settings(self.layouts.get(inbox, {}).get('settings', {}))
            except ValueError:
                values = validate_settings({})
            if (self.firmware_version(inbox, screen) or (0, 0, 0)) < (0, 2, 44):
                keys = [key for key in keys if key not in ('auto_home', 'auto_home_seconds')]
            # Dark mode, the page buttons, the home key and the Dock that stands came after the screens took over their settings: firmware
            # that gets them with the layout lacks them.
            keys = [key for key in keys if key not in ('dark_mode', 'page_buttons', 'home_button', 'loop_pages', 'dock_standing')]
            return {'owner': 'layout', 'values': values, 'keys': keys, 'unavailable': [], 'rotations': list(turns),
                    'switches': switches, 'calibrate': calibrate}
        # Only the settings this screen has an entity for: one added in later firmware stays out of the panel.
        keys = [key for key in keys if key in entities]
        values = {key: setting_from_state(key, self.ha.states.get(entities[key])) for key in keys}
        # `rotations` are the angles this screen's glass allows (app 0.2.94): the editor offers those and no others.
        return {'owner': 'screen', 'values': values, 'keys': keys, 'unavailable': [key for key in keys if values[key] is None],
                'rotations': list(turns), 'switches': switches, 'calibrate': calibrate}

    def settings_states_key(self):
        """The states of every setting entity, so the sync loop notices a change the editor should show."""
        states = self.ha.states
        return tuple((entity, states.get(entity, {}).get('state')) for device in self.setting_index().values()
                     for entity in device.values())

    def store_settings(self, inbox, settings, screen=None, on_screen=False):
        """Settings of a screen that does not own them, kept with its layout.

        `on_screen`: the screen reported them itself. The layout message it holds is then brought in step
        without sending it back, which could undo a change it made after reporting this one; its revision
        stays, so the next ping still matches."""
        base = self.layouts.get(inbox) or {'title': (screen or {}).get('name') or screen_t('screen.status.home'), 'tiles': []}
        previous = self.store.get(inbox)
        grid = self.record_grid(inbox, previous) or (screen_grid_of_record(previous) if previous and previous['format'] == PAGE_FORMAT else None)
        layout = validate_layout({**base, 'settings': settings}, grid=grid)
        if not previous:
            if grid is None: raise LayoutError(t('addon.errors.pages.source_grid'))
            record = migrate_legacy(base, grid)
            self.store.save(inbox, record['layout'], None, settings=settings, grid=grid)
        else:
            self.store.save_settings(inbox, settings)
        if on_screen and inbox in self.sent:
            self.sent[inbox] = {**self.sent[inbox], 'layout': self.layout_message(inbox, layout, screen or self.screen(inbox) or {})}
        self.notify()

    def check_turn(self, screen, angle):
        """Refuse a turn this screen cannot make: any turn on firmware that cannot turn, a quarter turn on glass that
        is not square (Manager.turns). 0 is always fine."""
        if not angle:
            return
        turns = self.turns(screen)
        if not turns:
            raise ValueError(t('addon.errors.settings.rotation', version=version_text(ROTATION_MIN_FIRMWARE)))
        if angle not in turns:
            raise ValueError(t('addon.errors.settings.rotation_quarter'))

    def screen_setting_event(self, event):
        """A screen reported a setting that changed on it (its settings page, one of its entities).

        A screen that owns its settings needs nothing here: its entities carry the change. Older firmware gets
        it kept with the layout, without the layout being sent back."""
        inbox = self.aliases.get(event.get('inbox'), event.get('inbox'))
        if inbox not in self.layouts:
            return
        screen = self.screen(inbox)
        if screen is not None and self.setting_entities(screen) is not None:
            return
        key, value = event.get('key'), event.get('value')
        stored = validate_settings(self.layouts[inbox].get('settings', {}))
        if key not in stored or key == 'show_clock':
            return
        settings = dict(stored)
        settings[key] = value == '1' if type(stored[key]) is bool else int(value)
        if key == 'brightness':
            for dim in ('standby_brightness', 'night_brightness'):
                settings[dim] = min(settings[dim], settings[key])
        settings = validate_settings(settings)
        # A screen reporting what it already has (an automation setting the same value on every light change).
        if settings != stored:
            self.store_settings(inbox, settings, screen, on_screen=True)

    async def change_settings(self, inbox, changes):
        """Settings from the editor: on the screen itself when it owns them, else kept with its layout, which the
        sync loop then sends. Returns the settings as the editor shows them afterwards."""
        inbox = self.aliases.get(inbox, inbox)
        screen = self.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        view = self.settings_view(screen)
        if not isinstance(changes, dict) or not changes or set(changes) - set(view['keys']):
            raise ValueError(t('addon.errors.settings.unknown'))
        if view['owner'] == 'screen' and not screen.get('online'):
            raise ValueError(t('addon.errors.settings.offline'))
        # The entities' names, as Home Assistant shows them (the firmware names them in English).
        missing = [SETTING_ENTITIES[key][1] for key in changes if key in view['unavailable']]
        if missing:
            raise ValueError(t('addon.errors.settings.unavailable', names=', '.join(missing)))
        # A setting Home Assistant cannot read (its entity is off) is checked at its default.
        wanted = {**{key: value for key, value in view['values'].items() if value is not None}, **changes}
        if 'brightness' in changes and type(changes['brightness']) is int:
            # A lower brightness pulls both dim levels down with it, as on the screen.
            for dim in ('standby_brightness', 'night_brightness'):
                if dim not in changes:
                    wanted[dim] = min(wanted.get(dim, SETTING_RULES[dim][0]), changes['brightness'])
        merged = validate_settings(wanted)
        self.check_turn(screen, merged['rotation'])
        if view['owner'] == 'layout':
            self.store_settings(inbox, merged, screen)
            self.ha.changed.set()
            return self.settings_view(screen)
        entities = self.setting_entities(screen)
        # Brightness first: the screen keeps both dim levels at or below it.
        for key in sorted(changes, key=lambda key: (key != 'brightness', list(SETTING_RULES).index(key))):
            if merged[key] != view['values'][key]:
                await self.ha.call(*setting_action(key, entities[key], merged[key]))
        return self.settings_view(screen)

    # ----- Language & region (app 0.2.90) -----
    def language_changed(self):
        """The screens' language may have changed (Settings -> Language & region, or Home Assistant's own): the words for
        states come again in it, every screen gets all its messages anew, and each screen's YAML gets the language its
        next firmware update builds in, which makes that update show."""
        self.resolve_clock_pin()
        self.set_screens()
        self.ha.services_changed.set()
        self.sent.clear()
        self.write_languages()
        self.ha.changed.set()
        self.notify()

    def time_zone_changed(self):
        """Home Assistant moved to another time zone. Its ESPHome integration reads the zone once, when it connects to a
        screen, and answers every later time request with that one, so a screen would keep the old hour until Home
        Assistant restarts. Each screen's integration is loaded again, and the screen takes the new zone as it connects."""
        if self._clock_resync is None or self._clock_resync.done():
            self._clock_resync = asyncio.get_running_loop().create_task(self.resync_clocks())

    async def resync_clocks(self):
        zone = getattr(self.ha.time_zone, 'key', self.ha.time_zone)
        for screen in self.screens():
            try:
                entry = await self.entry_of(screen)
                await self.ha.reload_entry(entry)
                LOG.info('%s follows Home Assistant to the time zone %s', screen['name'], zone)
            except (ValueError, ConnectionError, TimeoutError, ClientError) as error:
                LOG.warning('%s keeps its time zone until it reconnects: %s', screen['name'], error)

    def write_languages(self):
        """Every paired screen's YAML says the language of its next build (the LANGUAGE substitution)."""
        language, profiles = self.region.language(), self.firmware.profile_names()
        for screen in self.screens():
            profile, _ = self.updates.resolve(screen, profiles)
            if not profile:
                continue
            try:
                if self.firmware.set_language(profile, language):
                    LOG.info('%s builds in %s from its next update', profile, language)
            except (OSError, ValueError, yaml.YAMLError) as error:
                LOG.warning('Could not write the language into %s (%s)', profile, error)
