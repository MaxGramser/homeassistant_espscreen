"""What the screens do when an alarm goes off, set once per alarm on the editor's Events page (docs/ALARM_PANEL.md).

Per alarm panel of Home Assistant this keeps three choices:

- `screens`: which screens open the keypad by themselves when the panel goes off or counts someone in. "all" (the
  default, also for a screen added later) or a list of screen ids. A chosen screen without the panel on a tile gets it
  as a tile without a cell (`bar: True`, core.BAR_CARDS_FEATURE, the way an entity of the top bar comes), so its card
  can open; a screen that is not chosen gets `alarm_wake: "off"` on the panel's tiles and stays quiet.
- `send_after`: after how many digits the code sends itself, "off" (the OK key, the default) or 4 to 8
  (catalogue/alarm_control_panel.yaml). Home Assistant never says how long a code is, and one alarm has the same codes
  on every screen, so it is the alarm's, not a tile's.
- `after`: where the screen goes on which the right code was typed: "back" (the page it was on, the default), "page" (one
  of its pages, in `pages` by screen), "standby" (its screensaver, or dark) or "stay" (the alarm's card stays). Every
  other screen the alarm woke goes back to what it did by itself, so that is no choice.
- `pages`: per screen the id of that page, which stays with it however the pages are ordered. A screen without one, or
  whose page is gone, opens its page 1 (the home page).

Beside the choices it reads why a panel did not do what was asked (`refusal`): Alarmo takes the action, changes nothing
and fires REFUSED_EVENT with the reason, for arming and disarming alike.

A panel nobody set keeps the defaults and is not stored. The screen itself decides the rest: it wakes when a state
arrives (alarm_state_arrived in the firmware), so nothing here waits on Home Assistant's events.
"""
import json
import re
import threading
import time
from pathlib import Path

import atomic
import catalogue

VERSION = 1
# Alarmo's event (its event.py): `reason` is invalid_code, open_sensors (with `sensors`) or not_allowed.
REFUSED_EVENT = 'alarmo_failed_to_arm'
REASONS = {'invalid_code': 'code', 'open_sensors': 'open'}
# How long a refusal travels with the panel's messages: the screen's own attempt lives ten seconds.
REFUSED_SECONDS = 15
# The states in which a panel may report a code_format of its own for disarming; Alarmo reports the one of the state it
# is in, so a panel that is disarmed says nothing about what disarming will ask.
AT_REST = ('disarmed', 'unavailable', 'unknown')
DOMAIN = 'alarm_control_panel'
ALL = 'all'
# off, then the lengths a code may have; the screen takes the same range (alarm_panel::send_after).
SEND_AFTER = tuple(catalogue.of_type(DOMAIN)['send_after'])
# Where the screen goes after the right code; the screen reads the same words, and for a page its number
# (alarm_panel::after, page_number).
AFTER = ('back', 'page', 'standby', 'stay')
PAGE_ID = re.compile('[0-9a-f]{16}')


def is_alarm(entity):
    return isinstance(entity, str) and entity.startswith(DOMAIN + '.')


def page_number(layout, page):
    """The place, 1 up, of the page with this id in a screen's layout; of its home page when it has no such page. The
    option travels with the layout it was counted in, so the screen never opens another page."""
    ids = [one['id'] for one in (layout or {}).get('pages') or []]
    return next((ids.index(one) + 1 for one in (page, (layout or {}).get('homePageId')) if one in ids), 1)


def refusal(body, states, now=None):
    """(panel, {'af': [id, reason, names], 'until'}) of a REFUSED_EVENT, None for one that says nothing a screen shows."""
    entity, reason = body.get('entity_id'), REASONS.get(body.get('reason'))
    if not is_alarm(entity) or not reason:
        return None
    now = time.time() if now is None else now
    sensors = body.get('sensors') if reason == 'open' and isinstance(body.get('sensors'), list) else []
    names = ', '.join(str((states.get(s, {}).get('attributes') or {}).get('friendly_name') or s) for s in sensors if isinstance(s, str))
    while len(names.encode()) > 48:
        names = names[:-1]
    # The id only tells one refusal from the next: milliseconds, in the 31 bits the screen reads.
    return entity, {'af': [int(now * 1000) & 0x7fffffff, reason, names], 'until': now + REFUSED_SECONDS}


def asks_code(state):
    """Whether a panel asks a code to disarm, as far as it says: one at rest without a code_format may still ask (Alarmo)."""
    state = state or {}
    return bool((state.get('attributes') or {}).get('code_format')) or state.get('state') in (None, *AT_REST)


class AlarmScreens:
    def __init__(self, data_dir):
        self.path = Path(data_dir) / 'alarm_screens.json'
        self.lock = threading.RLock()
        try:
            data = json.loads(self.path.read_text())
        except (OSError, ValueError):
            data = {}
        alarms = data.get('alarms') if isinstance(data, dict) else None
        self.alarms = {entity: self.clean(choice) for entity, choice in (alarms or {}).items() if is_alarm(entity) and isinstance(choice, dict)}
        self.alarms = {entity: choice for entity, choice in self.alarms.items() if choice}

    @staticmethod
    def clean(choice):
        """What of `choice` differs from the defaults, in the stored shape: {} for an alarm that keeps them."""
        out = {}
        screens = choice.get('screens', ALL)
        if isinstance(screens, list):
            out['screens'] = sorted({str(s) for s in screens if isinstance(s, str) and s})
        send_after = str(choice.get('send_after', SEND_AFTER[0]))
        if send_after in SEND_AFTER[1:]:
            out['send_after'] = send_after
        after = str(choice.get('after', AFTER[0]))
        if after in AFTER[1:]:
            out['after'] = after
        pages = choice.get('pages')
        if after == 'page' and isinstance(pages, dict):
            out['pages'] = {str(screen): page for screen, page in sorted(pages.items())
                            if screen and isinstance(page, str) and PAGE_ID.fullmatch(page)}
        return out

    def save(self):
        with self.lock:
            atomic.write_text(self.path, json.dumps({'version': VERSION, 'alarms': self.alarms}, separators=(',', ':')), 0o644)

    def key(self):
        """Changes whenever a choice does: a screen's messages are written anew then (page_service.sync_pages)."""
        return json.dumps(self.alarms, sort_keys=True)

    # ---- one alarm ----
    def choice(self, entity):
        stored = self.alarms.get(entity) or {}
        return {'screens': stored.get('screens', ALL), 'send_after': stored.get('send_after', SEND_AFTER[0]),
                'after': stored.get('after', AFTER[0]), 'pages': dict(stored.get('pages') or {})}

    def set(self, entity, screens, send_after, after=None, pages=None):
        """Keep the choices of one alarm; ValueError for a choice that is none. `after` or `pages` None, from an editor
        that does not know it, leaves that choice as it is."""
        if not is_alarm(entity):
            raise ValueError('not an alarm panel')
        if screens != ALL and not (isinstance(screens, list) and all(isinstance(s, str) and s for s in screens)):
            raise ValueError('screens')
        if str(send_after) not in SEND_AFTER:
            raise ValueError('send_after')
        if after is None:
            after = self.choice(entity)['after']
        if str(after) not in AFTER:
            raise ValueError('after')
        if pages is None:
            pages = self.choice(entity)['pages']
        if not isinstance(pages, dict) or not all(isinstance(page, str) and PAGE_ID.fullmatch(page) for page in pages.values()):
            raise ValueError('pages')
        choice = self.clean({'screens': screens, 'send_after': str(send_after), 'after': str(after), 'pages': pages})
        with self.lock:
            if choice:
                self.alarms[entity] = choice
            else:
                self.alarms.pop(entity, None)
            self.save()
        return self.choice(entity)

    def wakes(self, entity, inbox):
        """Whether this screen opens the keypad by itself when the alarm goes off."""
        screens = self.choice(entity)['screens']
        return screens == ALL or inbox in screens

    # ---- what a screen gets ----
    def options(self, entity, inbox, layout=None):
        """What every tile of the alarm on this screen carries besides its own options; `layout` is the one they go with."""
        choice = self.choice(entity)
        after = str(page_number(layout, choice['pages'].get(inbox))) if choice['after'] == 'page' else choice['after']
        return {**({'send_after': choice['send_after']} if choice['send_after'] != SEND_AFTER[0] else {}),
                **({'alarm_after': after} if after != AFTER[0] else {}),
                **({} if self.wakes(entity, inbox) else {'alarm_wake': 'off'})}

    def with_options(self, tile, inbox, layout=None):
        """`tile` with the alarm's options, unchanged for any other tile."""
        if not is_alarm(tile.get('entity')):
            return tile
        extra = self.options(tile['entity'], inbox, layout)
        return {**tile, 'options': {**(tile.get('options') or {}), **extra}} if extra else tile

    @staticmethod
    def panels(states):
        """The alarm panels Home Assistant has, in the order of their ids."""
        return sorted(entity for entity in states if is_alarm(entity))

    def watched(self, inbox, states):
        """The alarms this screen opens by itself when they go off, on a tile or not."""
        return [entity for entity in self.panels(states) if self.wakes(entity, inbox)]

    def tiles(self, inbox, states, placed, layout=None):
        """The tiles without a cell this screen gets for its alarms: one per alarm it watches that is not on one of
        `placed` (its tiles and the tiles of its top bar)."""
        on = {tile.get('entity') for tile in placed}
        return [self.with_options({'entity': entity, 'name': '', 'bar': True}, inbox, layout)
                for entity in self.watched(inbox, states) if entity not in on]

    def view(self, states):
        """For the Events page: every alarm panel with its choices, and the code lengths that may be chosen. The screens
        to choose from are the editor's own list (its inventory)."""
        return {'alarms': [{'entity': entity, 'name': (states.get(entity, {}).get('attributes') or {}).get('friendly_name') or entity,
                            'code': asks_code(states.get(entity)), **self.choice(entity)}
                           for entity in self.panels(states)],
                'send_after': list(SEND_AFTER)}
