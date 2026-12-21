"""Several alerts on one screen at once (firmware 0.78.0+; components/smart_display/alert_life.h).

A screen keeps up to five alerts: the card shows one and the rest wait behind it. Beside the alert's own action the app
then has to say which alert it means, in the op `alert` to a screen whose hello says FEATURE:

- `ring` before an alert that stands for a doorbell's ring (a screen without live pictures): it goes before the others;
- `end` with a title: that alert ends, wherever it waits;
- `unring`: the ring's alert ends, answered on another screen.

An older screen has one alert, so there the action dismiss_alert means the same as ever.

Two things are kept here. The actions behind an alert's buttons, per screen and per title, as an alert that comes does
not end the one that stood. And which alert an ending was about: an automation that answers a press on one screen with
esp_screens_dismiss_alert, so that the alert goes everywhere, names no title. Home Assistant says what started it (the
event's context, whose parent is the press), so it ends that alert and not another one that waits behind it.
"""
from collections import OrderedDict

FEATURE = 'alert_pile'
OP = 'alert'
MOST = 5   # alert_life::MOST
ENDS = 50  # the last presses whose title is remembered


def same_title(sent, shown):
    """Whether a screen's title is the one an automation sent: trimmed and cut short for the card (screen_alert::make)."""
    sent, shown = str(sent or '').strip(' \t\r\n'), str(shown or '')
    if sent == shown or not sent:
        return True  # an alert without a title shows the screen's own word for one
    raw, cut = sent.encode(), shown.encode()
    return shown.endswith('...') and len(raw) > len(cut) and raw.startswith(cut[:-3])


def message(what, title=''):
    return {'v': 1, 'op': OP, 's': what, 't': title[:200]}


class Actions(dict):
    """{node: [(title, key, buttons)]}: what the buttons of the alerts on each screen do, the newest last."""

    def stands(self, node, title, key, buttons, pile):
        """An alert with actions (`key` and `buttons`), or without (None), came on a screen."""
        self.ends(node, title if pile else None)
        if buttons:
            self[node] = [*self.get(node, ()), (title, key, buttons)][-MOST:]

    def ends(self, node, title=None):
        """The alert of `title` ended there, or every alert; what its buttons were to do, or None."""
        rows = self.get(node, [])
        gone = [row for row in rows if title is None or same_title(row[0], title)][-1:] if title is not None else rows
        left = [row for row in rows if row not in gone]
        if left:
            self[node] = left
        else:
            self.pop(node, None)
        return gone[-1][1:] if gone else None

    def done(self, key):
        """The button was pressed on one screen: its action runs once, however many screens show the alert."""
        for node in list(self):
            left = [row for row in self[node] if row[1] != key]
            if left:
                self[node] = left
            else:
                del self[node]


class Presses:
    """The title of each alert a person ended, by the id of the event's context."""

    def __init__(self):
        self.titles = OrderedDict()

    def heard(self, event):
        """An esphome.screen_alert event of Home Assistant came by."""
        body, context = event.get('data') or {}, event.get('context') or {}
        if body.get('action') in ('ok', 'button2') and body.get('title') and context.get('id'):
            self.titles[context['id']] = body['title']
            while len(self.titles) > ENDS:
                self.titles.popitem(last=False)

    def meant(self, event):
        """The data of an esp_screens_dismiss_alert event, with the title it is about when a press started it."""
        body = event.get('data') or {}
        title = None if body.get('title') else self.titles.get((event.get('context') or {}).get('parent_id'))
        return {**body, 'title': title} if title else body
