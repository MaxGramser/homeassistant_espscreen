"""Home Assistant's own words and units: of states, of the choices of an action, in the language a screen or the editor
speaks."""
from datetime import timezone
from zoneinfo import ZoneInfo

import i18n
from home_assistant.answers import Refused


class Words:
    def boot_words(self):
        self.time_zone = None
        # Home Assistant's time zone changed (a screen in a van that crosses one): the manager resyncs the
        # screens' clocks, which Home Assistant's ESPHome integration only tells a screen when it connects.
        self.on_time_zone = lambda: None
        # The home's name in Home Assistant (get_config `location_name`): the energy card names the house with it, as
        # Home Assistant's own live power view does.
        self.location_name = ''
        self.country = None
        # Integrations by what Home Assistant calls them (read_integration_names).
        self.integration_names = {}
        # Home Assistant's unit system; a climate entity's temperature carries no unit of its own.
        self.units = {}
        # Home Assistant's version (get_config), such as 2026.12.1: the MCP server goes by it (mcp_server/door.py).
        self.version = None
        # Home Assistant's own language (get_config), and the one the screens speak (Settings -> Language & region,
        # app 0.2.90), in which the words for states are fetched; the manager binds `language_of`.
        self.ha_language = None
        self.language_of = lambda: 'en'
        self.config_stale = False
        self.on_config = lambda: None
        # Home Assistant's own names and descriptions of actions and their fields (frontend/get_translations), for Perform
        # action (app 0.2.67); `get_services` has carried no translated names since 2025.10. Per language (app 0.2.90): the
        # screens' one first, an editor in another language asks for its own (service_names_in).
        self.service_names, self.service_names_by_language = {}, {}
        # Home Assistant's words for states (frontend/get_translations `entity_component` and `entity`), which a tile shows
        # where it would show the raw state (app 0.2.67): per language, the screens' and English (app 0.2.90), so a screen
        # whose firmware predates the languages keeps English words (state_words).
        self.words_by_language = {}

    @property
    def state_words(self):
        """Home Assistant's words for states in the language of the screen being written for (i18n.SCREEN), else in the
        screens' language."""
        context = i18n.SCREEN.get()
        language = context.get('language') if context else None
        words = self.words_by_language
        return words.get(language) or words.get(self.language_of()) or words.get('*') or {}

    @state_words.setter
    def state_words(self, words):
        """One set of words for every language (tests, a Home Assistant that answers in one language only)."""
        self.words_by_language = {'*': dict(words or {})}

    def display_precision(self, entity):
        """A sensor's display precision as Home Assistant's entity settings show it (entity-registry-settings-editor.ts):
        the one chosen there (`own`, None for Default), the one its integration suggests (`suggested`, what Default
        means), and whether it can be chosen at all: only an entity in the registry has settings."""
        entry = next((item for item in self.registry or [] if isinstance(item, dict) and item.get('entity_id') == entity), None)
        options = ((entry or {}).get('options') or {}).get('sensor') or {}
        whole = lambda value: value if type(value) is int and 0 <= value <= 6 else None
        return {'own': whole(options.get('display_precision')), 'suggested': whole(options.get('suggested_display_precision')),
                'editable': entry is not None}

    async def set_display_precision(self, entity, precision):
        """The display precision of a sensor, set in Home Assistant itself as its entity settings set it
        (config/entity_registry/update with the sensor's options): every dashboard, tile and top bar follows it. None is
        Default. The registry entry is changed here at once; Home Assistant's registry event brings the rest."""
        # Home Assistant replaces the sensor's options as a whole, so they go back as they are with only the precision
        # changed, as its dialog sends them (the integration's suggested precision stays).
        entry = next((item for item in self.registry or [] if isinstance(item, dict) and item.get('entity_id') == entity), None)
        options = {**(((entry or {}).get('options') or {}).get('sensor') or {}), 'display_precision': precision}
        answer = await self.request('config/entity_registry/update', entity_id=entity, options_domain='sensor', options=options)
        entry = (answer or {}).get('entity_entry') if isinstance(answer, dict) else None
        if isinstance(entry, dict):
            self.registry = [entry if isinstance(item, dict) and item.get('entity_id') == entity else item for item in self.registry or []]
        return self.display_precision(entity)

    async def selector_words(self, language):
        """Home Assistant's words for the choices of an action's lists (component.<domain>.selector.<key>.options.<value>:
        a light's Flash is Short or Long), which its own action form shows; nothing when it does not answer."""
        try:
            found = await self.request('frontend/get_translations', language=language, category='selector')
        except (Refused, TimeoutError, ConnectionError):
            return {}
        resources = (found or {}).get('resources')
        return resources if isinstance(resources, dict) else {}

    async def read_integration_names(self, domains):
        """What Home Assistant calls these integrations (webostv: LG webOS TV), each asked for once; one it does not
        answer for keeps its domain."""
        for domain in sorted(set(domains) - set(self.integration_names)):
            try:
                found = await self.request('manifest/get', integration=domain)
            except (TimeoutError, ConnectionError):
                return
            except Refused:
                found = None
            name = (found or {}).get('name')
            self.integration_names[domain] = name if isinstance(name, str) and name else domain.replace('_', ' ').title()

    async def service_names_in(self, language):
        """Home Assistant's names of actions in `language` (the editor's), fetched once per language; the screens' own
        when Home Assistant doesn't answer."""
        if language == self.language_of() or not self.service_names_by_language:
            return self.service_names
        if language not in self.service_names_by_language:
            try:
                names = await self.request('frontend/get_translations', language=language, category='services')
                found = (names or {}).get('resources')
                self.service_names_by_language[language] = {**found, **await self.selector_words(language)} if isinstance(found, dict) and found else self.service_names
            except (Refused, TimeoutError, ConnectionError):
                return self.service_names
        return self.service_names_by_language[language]

    async def read_config(self):
        """Units, time zone and language from Home Assistant's core config; again when someone changes them there."""
        self.config_stale = False
        try:
            config = await self.request('get_config')
            self.units = config.get('unit_system') or {}
            self.version = config.get('version') if isinstance(config.get('version'), str) else None
            zone = ZoneInfo(config.get('time_zone') or 'UTC')
            moved = isinstance(self.time_zone, ZoneInfo) and self.time_zone.key != zone.key
            self.time_zone = zone
            # The country the home is in (NL), which the plugin store reads (plugins/at_home.py).
            self.country = config.get('country') if isinstance(config.get('country'), str) else None
            self.location_name = config.get('location_name') if isinstance(config.get('location_name'), str) else ''
            language = config.get('language')
            changed = isinstance(language, str) and language != self.ha_language
            self.ha_language = language if isinstance(language, str) else self.ha_language
            if changed:
                self.on_config()
            if moved:
                self.on_time_zone()
        except (Refused, TimeoutError, ConnectionError, ValueError, TypeError, AttributeError, KeyError):
            self.time_zone = self.time_zone or timezone.utc
