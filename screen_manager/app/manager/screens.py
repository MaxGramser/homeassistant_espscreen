"""The screens Home Assistant has: which they are, what each runs and can do, and what is asked of one by its name."""
import chip_revision
import feedback
import i18n
import lan_address
import preview_questions
import reports
import screen_labels
from core import (BAR_CARDS_FEATURE, BOARD_KEYS, board_of, device_prefixes, discover, discover_screens, has_battery,
    HEADER_MIN_FIRMWARE, message_action, screen_firmware, screen_items, SECTIONS_FEATURE, SHAPES, TRANSPORT_MIN_FIRMWARE,
    version_text)
from i18n import t


class Screens:
    def boot_screens(self):
        # Does this screen work as you expect? One shared answer per board, with its own key (app 0.3.10).
        self.feedback = feedback.Feedback(self.path.parent / 'feedback.json')
        # My screen doesn't work right (app 0.4.91, reports.py): one troubleshooting report per screen, and the crashes
        # the app saw each screen reboot from.
        self.reports = reports.Reports(self, self.path.parent)
        # The names the editor shows instead of Home Assistant's (app 0.4.2).
        self.labels = screen_labels.ScreenLabels(self.path.parent / 'screen-labels.json')
        self._registry_source, self._registry_index = None, {}
        self._items_source, self._items = None, []
        self._screens_key, self._screens = None, []
        self._verified_screens_key, self._verified_screens = None, {}
        self._prefix_source, self._prefixes = None, {}

    def name_of(self, inbox):
        """The name this app gives the screen of `inbox` (its own label, else Home Assistant's), or the inbox."""
        screen = self.screen(inbox)
        return (self.labels.get(screen.get('device_id')) or screen['name']) if screen else inbox

    def caps_of_screen(self, screen):
        """The capability record of the screen's last hello (page_delivery.caps_of), or None until a hello in this run
        brought one (an older firmware's falls back on its features there)."""
        sender = self.page_senders.get(self.aliases.get(screen.get('id'), screen.get('id')))
        if sender is None or getattr(sender, 'protocol', None) is None:
            return None
        return dict(getattr(sender, 'caps', None) or {}) or None

    def has_battery(self, screen):
        """Whether this screen has a battery the top bar can show (core.has_battery): its Screen features or its hello
        while it is connected, else its board."""
        sender = self.page_senders.get(self.aliases.get(screen.get('id'), screen.get('id')))
        return has_battery(screen, getattr(sender, 'features', None) or ())

    def memory(self, inbox):
        """The memory this screen has for its tiles and what each tile costs (firmware 0.34.0+, tile_memory.h): the
        figures of its last hello or ping, `live` while it is connected; None when it never said."""
        sender = self.page_senders.get(inbox)
        live = getattr(sender, 'memory', None)
        memory = live or getattr(sender, 'last_memory', None)
        # Whether its tiles of the top bar count too (core.layout_cost): a screen that takes cards from its top bar; and its
        # pages' sections: a screen that draws them (any other is sent none).
        features = getattr(sender, 'features', None) or ()
        # And the alarms it wakes for (alarm_screens): one it has on no tile comes as a tile without a cell, which costs as one.
        alarms = self.alarm_screens.watched(inbox, self.ha.states) if BAR_CARDS_FEATURE in features else []
        return {**memory, 'live': live is not None, 'bar_cards': BAR_CARDS_FEATURE in features, 'sections': SECTIONS_FEATURE in features,
                **({'alarms': alarms} if alarms else {})} if memory else None

    def _discovered(self, inbox):
        """The screen as discovery sees it now, or None while it is not in Home Assistant's registry."""
        # Discovery is pure here: following renames can write storage, so it must
        # not run recursively from the store's migration callback.
        ha = self.ha
        items = self.screen_registry()
        key = (id(ha.registry), id(ha.devices), id(ha.areas), tuple(ha.states.get(item['entity_id'], {}).get('state') for item in items))
        if key != self._verified_screens_key:
            self._verified_screens_key = key
            self._verified_screens = {item['id']: item for item in discover_screens(items, ha.states, ha.devices, ha.areas)}
        return self._verified_screens.get(inbox)

    def set_screens(self):
        """What the app writes for the screens follows Settings -> Language & region (i18n.SCREENS)."""
        region = self.region
        i18n.set_screens(region.language(), region.number_style(), region.clock_24h(), region.group_min(), region.percent_space())

    def inventory(self):
        """(screens, every tile/top-bar entity): the full walk over the registry, for the editor and saving."""
        return discover(self.ha.registry, self.ha.states, self.ha.devices, self.ha.areas, list(getattr(self.ha, 'words_by_language', {}).values()))

    def screen_registry(self):
        """The few registry entries that describe screens; rebuilt only when HA delivers a new registry."""
        registry = getattr(self.ha, 'registry', [])
        if self._items_source is not registry:
            self._items_source, self._items = registry, screen_items(registry)
        return self._items

    def screens(self):
        """The paired screens, cached until the registry or one of the screens' own diagnostics changes.

        Costs a handful of dictionary lookups per screen instead of a walk over every entity in
        Home Assistant, so the sync loop can run it on every wake."""
        ha = self.ha
        items = self.screen_registry()
        key = (id(ha.registry), id(ha.devices), id(ha.areas), tuple(ha.states.get(item['entity_id'], {}).get('state') for item in items))
        if key != self._screens_key:
            self._screens_key, self._screens = key, discover_screens(items, ha.states, ha.devices, ha.areas)
            self.follow_renamed_inboxes(items)
        # A screen just added may still wait for the room New screen asked for (settle_rooms): it counts already, so a
        # first layout made in that moment starts with it too.
        return [{**screen, 'area': screen.get('area') or self.rooms.named(screen.get('node'), getattr(ha, 'areas', []))}
                for screen in self._screens]

    def chip_of_profile(self, file):
        """What this app knows of the chip of the screen a profile builds, without a cable (chip_revision.known): the
        screen's own "Screen chip" sensor, else its Override YAML. None when neither says."""
        profiles = self.firmware.profile_names()
        screen = next((s for s in self.screens() if self.updates.resolve(s, profiles)[0] == file), None)
        try:
            override = self.firmware.override(file).get('content')
        except (OSError, ValueError):
            override = None
        return chip_revision.known(screen, override)

    def screen(self, inbox):
        preview = preview_questions.asking(inbox)
        if preview:
            return preview.screen
        screens = self.screens()
        inbox = self.aliases.get(inbox, inbox)
        return self.with_its_board(next((s for s in screens if s['id'] == inbox), None))

    def with_its_board(self, screen):
        """The screen with the board package its profile builds from while it says no board itself: off or restarting, its
        "Screen board" sensor says nothing. Without it a save for a screen that is off was judged as one for a board
        that can do nothing: refused for a camera on it, or kept without its sections (a Guition 7, 2026-12-23)."""
        if screen is None or screen.get('package') or (board_of(screen) in SHAPES and not screen.get('board_hinted')):
            return screen
        package = self.package_of(screen)
        return {**screen, 'package': package} if package else screen

    async def link_base(self, screen):
        """Where `screen` fetches this app's pictures: Home Assistant's address on the screen's own network (GitHub #276)."""
        return await lan_address.base_url(self.ha.request, near=(screen or {}).get('ip'))

    def device_prefixes(self, device):
        registry = getattr(self.ha, 'registry', [])
        if self._prefix_source is not registry:
            self._prefix_source, self._prefixes = registry, {}
        if device not in self._prefixes:
            self._prefixes[device] = device_prefixes(registry, device)
        return self._prefixes[device]

    async def entry_of(self, screen, missing='addon.errors.remove.no_entry'):
        """The ESPHome integration behind a screen: the one entry of its Home Assistant device that ESPHome owns."""
        device = next((d for d in getattr(self.ha, 'devices', []) if d.get('id') == screen.get('device_id')), None)
        entries = await self.ha.esphome_entries()
        mine = [entry for entry in (device or {}).get('config_entries') or [] if entry in entries]
        if len(mine) != 1:
            raise ValueError(t(missing))
        return mine[0]

    def node_of(self, screen):
        """The screen's device name, also while it is offline and says none: the one it last said (page_capabilities), else
        the one in the YAML it is built from."""
        inbox = self.aliases.get(screen['id'], screen['id'])
        return screen.get('node') or self.page_capabilities.node(inbox, screen) or self.built_as(screen).get('node')

    def layout_sensors(self, screen):
        """The layout sensors this app published for a screen (publish_layouts), so they go with it.

        By its node name, and by the name they carry: an offline screen this app never spoke with has no node, and that
        may be exactly the screen somebody removes."""
        node = self.node_of(screen)
        found = {'sensor.esp_screens_' + node.replace('-', '_')} if node else set()
        title = f"{screen['name']} tiles"
        found |= {entity for entity, state in getattr(self.ha, 'states', {}).items()
                  if entity.startswith('sensor.esp_screens_') and (state.get('attributes') or {}).get('friendly_name') == title}
        return sorted(found)

    def built_as(self, screen, profiles=None):
        """What the YAML of this screen's profile says about it (firmware.profile_meta), or {}: the one thing that
        knows a screen while the screen itself says nothing (offline, or firmware from before the shape sensor)."""
        profile, _ = self.updates.resolve(screen, profiles)
        profiles = profiles if profiles is not None else self.firmware.profile_names()
        return (profiles.get(profile) or {}) if profile else {}

    def feedback_board(self, screen, profiles=None):
        """The website's id for this screen's model (the keys of boards.yaml are the website's own), or None for a board
        this app doesn't ship: never a guess from a name or a resolution."""
        board = board_of({**screen, 'package': self.package_of(screen, profiles)})
        return board if board in BOARD_KEYS else None

    def feedback_versions(self, screen):
        """The versions an answer shares: the screen's firmware and this app, as the website takes them."""
        changelog = getattr(self.updates, 'changelog', None) or []
        return {'firmware_version': feedback.clean_version(version_text(self.firmware_version(screen['id'], screen))),
                'addon_version': feedback.clean_version(changelog[0].get('app') if changelog else None)}

    def package_of(self, screen, profiles=None):
        """The board package the screen's profile builds from ("packages/waveshare43.yaml"), or None: what a screen looks
        like while it says nothing itself (offline, or firmware from before the shape sensor)."""
        return self.built_as(screen, profiles).get('package')

    def firmware_version(self, inbox, screen=None):
        """The firmware a screen's features go by: its sensor, or while that has no version (offline, restarting) the
        one Home Assistant's device registry kept (app 0.2.78); None when neither says (core.screen_firmware)."""
        if screen is None:
            screen = self.screen(inbox) or {}
        return screen_firmware(screen)

    def supports_header(self, inbox, screen=None):
        return (self.firmware_version(inbox, screen) or (0, 0, 0)) >= HEADER_MIN_FIRMWARE

    def supports_ping(self, inbox, screen=None):
        """Firmware 0.2.33+ answers a keepalive ping with its layout revision."""
        return (self.firmware_version(inbox, screen) or (0, 0, 0)) >= TRANSPORT_MIN_FIRMWARE

    def transport(self, inbox, screen=None):
        """The ESPHome action that takes a whole message (firmware 0.2.33+), or None for the text inbox."""
        if preview_questions.asking(inbox):
            return inbox   # told by its answer (send_auxiliary)
        if screen is None:
            screen = self.screen(inbox) or {}
        return message_action(screen.get('node')) if self.supports_ping(inbox, screen) else None
