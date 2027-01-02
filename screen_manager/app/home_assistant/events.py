"""The events this app follows: which ones, and who takes each. A question of a screen (a history, a camera, a page of a
library) waits in a queue of its own for the Manager's loop that answers it, because an answer often needs a result that
the reader of the websocket has to deliver; the rest is a change the app keeps at once. A new kind of question is a queue
and a row here, and a loop in manager/."""
import asyncio

import alarm_screens
import alert_pile
import button as button_tile
import calendar_feed
import doorbell
import energy_history
import light_effects
import media_library
import saver_menu
import signals
import speakers
import storage
import todo_feed
import vacuum_live
from core import ALERT_EVENT, BROADCAST_DISMISS, BROADCAST_EVENTS, TILE_EVENTS

REGISTRY_EVENTS = ('entity_registry_updated', 'device_registry_updated', 'area_registry_updated', 'floor_registry_updated')
SERVICE_EVENTS = ('service_registered', 'service_removed')
# Only for a Home Assistant without subscribe_entities (Link.follow_entities), which asks for it itself.
STATE_EVENT = 'state_changed'
# A plugin on a screen asks the app something (docs/PLUGINS.md): the event its tessera::send() fires.
PLUGIN_EVENT = 'esphome.screen_plugin'
CALL_EVENT = 'esphome.screen_call'


class Events:
    def boot_events(self):
        # A screen's own settings changed on its glass, for the sync loop.
        self.setting_events = []
        # What a screen asks, each for the loop of the Manager that answers it. {inbox, entity, hours}: the history of a
        # card as it opens (firmware 0.2.51+), Manager.card_history_loop.
        self.history_requests = asyncio.Queue()
        # {inbox, entity}: a camera opened full screen (firmware 0.2.57+), Manager.camera_loop.
        self.camera_requests = asyncio.Queue()
        # {inbox, entity, page}: the names a light's picker lists (firmware 0.2.70+), Manager.card_options_loop.
        self.options_requests = asyncio.Queue()
        # {inbox, entity, i, c, s, e, day}: a tap on a compact calendar event, Manager.calendar_loop.
        self.calendar_requests = asyncio.Queue()
        # {inbox, entity, i, a, n, t}: what a screen asks of a to-do list, Manager.todo_loop.
        self.todo_requests = asyncio.Queue()
        # {inbox, session, k, v}: a tap on the screensaver's card of the settings page, Manager.saver_menu_loop.
        self.saver_menu_requests = asyncio.Queue()
        # {inbox, session, rev, key, press}: a button tile with a Home Assistant action, Manager.button_loop.
        self.button_requests = asyncio.Queue()
        # A view of a period of the energy history, Manager.energy_loop.
        self.energy_requests = asyncio.Queue()
        # Somebody has a robot's map before them, Manager.robot_loop.
        self.robot_looks = asyncio.Queue()
        # A screen whose SD card came or went, Manager.storage_loop.
        self.storage_events = asyncio.Queue()
        # (event type, data): a folder of a player's library, an item to play, a speaker (firmware 0.24.0+),
        # Manager.media_loop.
        self.media_requests = asyncio.Queue()
        # A plugin's question to the app (tessera::send), Plugins.answer.
        self.plugin_requests = asyncio.Queue()
        # What Home Assistant's automations ask. (event type, data) of an alert for every screen, and of a screen's own
        # report of an alert's end: Manager.alert_loop.
        self.broadcasts = asyncio.Queue()
        self.alert_presses = alert_pile.Presses()  # which alert a dismissal is about that a press started
        # (event type, data) of a tile's setting (app 0.2.51+), Manager.tile_loop.
        self.tile_events = asyncio.Queue()
        # (event type, data) of the doorbell's events and a screen's report of a ring (docs/DOORBELL.md),
        # Manager.doorbell_loop.
        self.doorbell_events = asyncio.Queue()
        self.call_events = asyncio.Queue()      # Manager.call_loop
        self.signal_requests = asyncio.Queue()  # esp_screens_action, Manager.signal_loop
        self.scene_configs = {}  # scene -> (when, what it does), for the colours of its tile (Manager.scene_light)
        self.alarm_refusals = {}  # panel -> why it did not do what was asked (alarm_screens.refusal)
        self.takers = self.taken_by()

    def taken_by(self):
        """{event type: take(event, data)}: everything the app listens to."""
        waits, waits_named = self.waits, self.waits_named
        return {
            'esphome.screen_setting': self.take_setting,
            'esphome.screen_history': waits('history_requests'),
            'esphome.screen_camera': waits('camera_requests'),
            CALL_EVENT: waits('call_events'),
            alarm_screens.REFUSED_EVENT: self.take_refusal,
            light_effects.OPTIONS_EVENT: waits('options_requests'),
            calendar_feed.EVENT: waits('calendar_requests', 32),
            todo_feed.EVENT: waits('todo_requests', 64),
            saver_menu.EVENT: waits('saver_menu_requests', 16),
            button_tile.EVENT: waits('button_requests', 32),
            energy_history.EVENT: waits('energy_requests', 32),
            vacuum_live.EVENT: waits('robot_looks', 32),
            PLUGIN_EVENT: waits('plugin_requests', 32),
            storage.EVENT: waits('storage_events', 32),
            signals.ACTION: waits('signal_requests', 32),
            **dict.fromkeys((media_library.BROWSE_EVENT, media_library.PLAY_EVENT, speakers.SPEAKER_EVENT),
                            waits_named('media_requests')),
            **dict.fromkeys((*doorbell.EVENTS, doorbell.EVENT), waits_named('doorbell_events')),
            **dict.fromkeys(TILE_EVENTS, waits_named('tile_events')),
            **dict.fromkeys((*BROADCAST_EVENTS, ALERT_EVENT), self.take_alert),
            **dict.fromkeys(REGISTRY_EVENTS, lambda event, data: self.registry_changed.set()),
            **dict.fromkeys(SERVICE_EVENTS, self.take_service),
            'repairs_issue_registry_updated': lambda event, data: self.issues_changed.set(),
            'core_config_updated': self.take_config,
            'scene_reloaded': self.take_scenes,
            STATE_EVENT: self.take_state,
        }

    def waits(self, queue, most=None):
        """Into a queue; past `most` that wait, a question is dropped (a screen asks again)."""
        def take(event, data):
            waiting = getattr(self, queue)
            if most is None or waiting.qsize() < most:
                waiting.put_nowait(data)
        return take

    def waits_named(self, queue):
        """Into a queue that several events share, each with its type."""
        return lambda event, data: getattr(self, queue).put_nowait((event['event_type'], data))

    def take_event(self, event):
        take = self.takers.get(event.get('event_type'))
        if take is not None:
            take(event, event.get('data', {}))

    def take_setting(self, event, data):
        self.setting_events.append(data)
        self.changed.set()

    def take_refusal(self, event, data):
        said = alarm_screens.refusal(data, self.states)
        if said:
            panel, self.alarm_refusals[said[0]] = said
            self.dirty.add(panel)
            self.changed.set()

    def take_alert(self, event, data):
        """An alert or its end, and a screen's own report of an alert's end (app 0.2.91): the button may have an action
        behind it."""
        if event['event_type'] == ALERT_EVENT:
            self.alert_presses.heard(event)
        elif event['event_type'] == BROADCAST_DISMISS:
            data = self.alert_presses.meant(event)
        self.broadcasts.put_nowait((event['event_type'], data))

    def take_service(self, event, data):
        """Every action counts for what the editor offers (app 0.2.67); a screen's own also decide how the app talks to it."""
        self.esphome_services |= data.get('domain') == 'esphome'
        self.services_changed.set()

    def take_scenes(self, event, data):
        """A scene was saved in Home Assistant's editor, or scenes.yaml read again: their colours may be others."""
        self.scene_configs.clear()
        for entity in [entity for entity in self.states if entity.startswith('scene.')]:
            self.touched(entity)

    def take_config(self, event, data):
        """Settings -> System -> General in Home Assistant, such as its language (app 0.2.90)."""
        self.config_stale = True
        self.services_changed.set()

    def take_state(self, event, data):
        eid = data.get('entity_id')
        if data.get('new_state'):
            self.states[eid] = data['new_state']
        else:
            self.states.pop(eid, None)
        self.touched(eid)
