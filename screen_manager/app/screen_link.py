"""How each screen is connected, for the editor: its Wi-Fi signal or its network cable, how often it fell away, and whether
that is trouble.

The signal is what the screen says itself ("Wifi Signal", every ten minutes; every firmware has it). A screen that falls
away and is back with the same "Last boot" lost its connection; one with another boot restarted (an update, the power),
which says nothing about the Wi-Fi. At home a week of screens with an excellent signal still fell away dozens of times,
for less than a minute and nearly always for an update: so neither one weak reading nor one fall is news. A screen on its cable says so
("Connection", docs/ETHERNET.md); its last Wi-Fi reading then counts for nothing.

Trouble is what lasts: a weak signal for most of a day (`weak`), or a connection that keeps falling away (`falls`). What
was seen is kept in memory only: an app that just started says the signal and no more. tests/test_screen_link.py"""
from collections import deque
from datetime import datetime
import re

INTERVAL = 5                  # seconds between two looks
DAY = 24 * 3600
WEAK_DBM = -78                # one bar, as the screen's own top bar draws it (components/smart_display/wifi_status.h)
BARS = ((-60, 4), (-70, 3), (WEAK_DBM, 2))
SEEN_ENOUGH = 6 * 3600        # of signal, before it is judged
WEAK_SHARE = 0.75             # of that time
MANY_FALLS = 8                # in a day
SETTLE = 60                   # after its return, for the screen's new "Last boot" to come in
ON_CABLE = re.compile(r'Ethernet, (\d+ Mbit/s)?')  # what "Connection" says on the cable (packages/features/ethernet.yaml)
SAME_BOOT = 30                # seconds two readings of one boot may differ (the clock is set after the start)


def bars(dbm):
    """The signal in bars, 4 down to 1; 0 for no reading (wifi_status.h: bars)."""
    if dbm is None or not -127 < dbm < 0:
        return 0
    return next((count for least, count in BARS if dbm >= least), 1)


def boot_time(state):
    try:
        return datetime.fromisoformat(state).timestamp()
    except (TypeError, ValueError):
        return None


class Link:
    """One screen's connection over the last day."""

    def __init__(self):
        self.signal = None        # the last reading
        self.cable = None         # on its network cable: the speed, "" when it does not say one
        self.spans = deque()      # [from, to, weak]: the time the signal was seen, in pieces of one kind
        self.falls = deque()      # when it fell away and came back without a restart
        self.boot = None
        self.away = self.back = None

    def look(self, now, online, signal, boot, cable=None):
        self.cable = cable if online else None
        if not online:
            self.away, self.back = self.away or now, None
            self.signal = None
        else:
            self._judge_return(now, boot)
            self._see(now, None if cable is not None else signal)
        while self.falls and self.falls[0] <= now - DAY:
            self.falls.popleft()
        while self.spans and self.spans[0][1] <= now - DAY:
            self.spans.popleft()

    def _judge_return(self, now, boot):
        if self.away is not None:
            self.back = self.back or now
            if now - self.back < SETTLE:
                return
            if None not in (boot, self.boot) and abs(boot - self.boot) <= SAME_BOOT:
                self.falls.append(self.away)
            self.away = self.back = None
        self.boot = boot or self.boot

    def _see(self, now, signal):
        self.signal = signal if bars(signal) else None
        if self.signal is None:
            return
        weak, last = self.signal < WEAK_DBM, self.spans[-1] if self.spans else None
        if last and last[2] == weak and now - last[1] <= 3 * INTERVAL:
            last[1] = now
        else:
            self.spans.append([now, now, weak])

    def trouble(self, now):
        time_of = lambda kinds: sum(to - max(since, now - DAY) for since, to, weak in self.spans if weak in kinds)
        seen = time_of((True, False))
        if seen >= SEEN_ENOUGH and time_of((True,)) >= WEAK_SHARE * seen:
            return 'weak'
        return 'falls' if len(self.falls) >= MANY_FALLS else None

    def told(self, now):
        """What the editor shows of it."""
        return {'signal': self.signal, 'bars': bars(self.signal), 'falls': len(self.falls), 'trouble': self.trouble(now),
                'cable': self.cable}


class ScreenLinks:
    """Every screen's connection, by its Home Assistant device."""

    def __init__(self):
        self.links, self._source, self._sensors = {}, None, {}

    def sensors(self, registry):
        """{device: {'signal': entity, 'boot': entity, 'way': entity}}, rebuilt when Home Assistant delivers another registry."""
        if self._source is not registry:
            kinds = {'wifi signal': 'signal', 'last boot': 'boot', 'connection': 'way'}
            self._source, self._sensors = registry, {}
            for item in registry:
                kind = kinds.get(str(item.get('original_name') or '').lower())
                if kind and item.get('platform') == 'esphome' and item.get('device_id'):
                    self._sensors.setdefault(item['device_id'], {})[kind] = item['entity_id']
        return self._sensors

    def look(self, now, screens, registry, states):
        sensors, here = self.sensors(registry), {}
        for screen in screens:
            device = screen.get('device_id')
            if not device:
                continue
            mine = sensors.get(device, {})
            word = lambda kind: (states.get(mine.get(kind)) or {}).get('state')
            try:
                signal = round(float(word('signal')))
            except (TypeError, ValueError, OverflowError):
                signal = None
            here[device] = link = self.links.get(device) or Link()
            cable = ON_CABLE.fullmatch(word('way') or '')
            link.look(now, bool(screen.get('online')), signal, boot_time(word('boot')), cable and (cable[1] or ''))
        self.links = here

    def pause(self):
        """Home Assistant itself is away: what the screens did meanwhile is not known, so it counts for nothing."""
        for link in self.links.values():
            link.away = link.back = None

    def told(self, device, now):
        link = self.links.get(device)
        return link.told(now) if link else None
