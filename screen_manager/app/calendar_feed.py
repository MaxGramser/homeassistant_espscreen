"""The calendar card's events (firmware 0.56.0): what a calendar tile shows, fetched from Home Assistant, filtered by the
tile's own choices and packed for the screen (components/smart_display/calendar_card.h reads it as `x.cal`).

Home Assistant is the source: `calendar.get_events` for every calendar of a card in one call (Home Assistant expands
repeating events itself), the colour Home Assistant gives a calendar (its registry's `options.calendar.color`, else the
frontend's palette by the calendar's place among all calendars, as its calendar panel colours them), and its own names.
A date without a time is an all-day event whose end does not count (Home Assistant's rule). docs/CALENDAR.md says more.

A screen whose hello says `calendar_detail` gets each event short (`compact`): what its views draw, a title and a place
cut with an ellipsis, so a busy week fits the message; a tap on an event asks for the rest (`detail`, the screen's
`esphome.screen_calendar`, answered with op `calendar_event`). Every screen gets at most the events it keeps (`most`),
the nearest first, and the count of the rest.
"""
from __future__ import annotations

import json
from datetime import date, datetime, time as day_time, timedelta

import drawn_text

# ---- The tile's own choices (validated in core.validate_layout; the inspector writes them).
STYLES = ('events', 'busy_free', 'room')
WEEK_STARTS = ('today', 'monday')
BOOK_TEXT = 48
CREATE_EVENT = 1  # CalendarEntityFeature.CREATE_EVENT: the calendar takes new events (calendar.create_event)
START_VIEWS = ('auto', 'up_next', 'day', 'week', 'month')
MAX_CALENDARS = 6
MAX_WORDS = 8
AHEAD_DEFAULT, AHEAD_MAX = 14, 31
# Options the app keeps: the screen never needs them (it gets the events already filtered).
# "Status and booking" books on `book_on` (the tile's own calendar unless chosen; "none" books nowhere), with the place
# and the title it names: the app sends them with the events, for a calendar that takes new events.
OWN = ('calendars', 'places', 'words', 'hide_words', 'all_day', 'tentative', 'private', 'ahead', 'book_on', 'book_place', 'book_title')

# The frontend's palette (src/resources/theme/color/color.globals.ts, --color-1 .. --color-54) and the theme colours a
# calendar's colour picker may store by name (src/common/color/compute-color.ts THEME_COLORS).
PALETTE = (
    0x4269D0, 0xF4BD4A, 0xFF725C, 0x6CC5B0, 0xA463F2, 0xFF8AB7, 0x9C6B4E, 0x97BBF5, 0x01AB63, 0x094BAD, 0xC99000, 0xD84F3E,
    0x49A28F, 0x048732, 0xD96895, 0x8043CE, 0x7599D1, 0x7A4C31, 0x6989F4, 0xFFD444, 0xFF957C, 0x8FE9D3, 0x62CC71, 0xFFADDA,
    0xC884FF, 0xBADEFF, 0xBF8B6D, 0x927ACC, 0x97EE3F, 0xBF3947, 0x9F5B00, 0xF48758, 0x8CAED6, 0xF2B94F, 0xEFF26E, 0xE43872,
    0xD9B100, 0x9D7A00, 0x698CFF, 0x00D27E, 0xD06800, 0x009F82, 0xC49200, 0xCBE8FF, 0xFECDDF, 0xC27EB6, 0x8CD2CE, 0xC4B8D9,
    0xF883B0, 0xA49100, 0xF48800, 0x27D0DF, 0xA04A9B, 0x4269D0)
THEME_COLORS = {
    'primary': 0x03A9F4, 'accent': 0xFF9800, 'red': 0xF44336, 'pink': 0xE91E63, 'purple': 0x926BC7, 'deep-purple': 0x6E41AB,
    'indigo': 0x3F51B5, 'blue': 0x2196F3, 'light-blue': 0x03A9F4, 'cyan': 0x00BCD4, 'teal': 0x009688, 'green': 0x4CAF50,
    'light-green': 0x8BC34A, 'lime': 0xCDDC39, 'yellow': 0xFFEB3B, 'amber': 0xFFC107, 'orange': 0xFF9800,
    'deep-orange': 0xFF6F22, 'brown': 0x795548, 'light-grey': 0xBDBDBD, 'grey': 0x9E9E9E, 'dark-grey': 0x606060,
    'blue-grey': 0x607D8B, 'black': 0x000000, 'white': 0xFFFFFF}

# The flags the screen reads (calendar_card.h).
ALL_DAY, TENTATIVE, PRIVATE = 1, 2, 4
# Room for the card's part of the state message: the whole message stays under 4096 bytes (page_delivery.MAX_MESSAGE).
BUDGET = 2600
TITLE_BYTES, PLACE_BYTES, NOTES_BYTES = 48, 32, 160
# A compact event's title and place (the screen asks for the rest on a tap), and what the answer to that tap carries.
# Only the nearest few carry their place (the agenda's rows and up next draw it; the week and the month do not).
SHORT_TITLE, SHORT_PLACE, PLACED = 28, 20, 8
DETAIL_TITLE, DETAIL_PLACE, DETAIL_NOTES = 120, 96, 480
# The screen's feature for compact events and the questions of a tap; the event it asks with, and the op it is answered by.
FEATURE = 'calendar_detail'
EVENT = 'esphome.screen_calendar'
# The events a screen keeps (page_receiver.cpp): 80 with PSRAM, 48 without; a firmware from before `calendar_detail`
# keeps 24 without PSRAM.
KEEPS_PSRAM, KEEPS, KEEPS_BEFORE = 80, 48, 24
# How long fetched events stay fresh; a calendar's own state change fetches again at once (manager/calendars.py).
SECONDS = 120


def calendars_of(tile):
    """The calendars of a card: the tile's own first, then the ones its options add, each once."""
    out = [tile['entity']]
    for entity in (tile.get('options') or {}).get('calendars') or []:
        if isinstance(entity, str) and entity.startswith('calendar.') and entity not in out:
            out.append(entity)
    return out[:MAX_CALENDARS]


def ahead_of(tile):
    value = (tile.get('options') or {}).get('ahead', AHEAD_DEFAULT)
    return value if isinstance(value, int) and 1 <= value <= AHEAD_MAX else AHEAD_DEFAULT


def window(today, ahead):
    """(first day, day after the last) to ask for: from the Monday of this week (the week view shows the days before
    today), through `ahead` days, and the whole month glance: six weeks from the Monday on or before the 1st."""
    first = today.replace(day=1)
    glance = first - timedelta(days=first.weekday())
    start = min(today - timedelta(days=today.weekday()), glance)
    end = max(today + timedelta(days=ahead + 1), glance + timedelta(days=42))
    return start, end


def colour_of(entity, entry, every):
    """Home Assistant's colour for a calendar: its registry's own (a #rrggbb or a theme colour's name), else the palette's
    at its place among all calendars sorted by id, as the frontend's calendar panel picks it."""
    chosen = (((entry or {}).get('options') or {}).get('calendar') or {}).get('color')
    if isinstance(chosen, str):
        text = chosen.strip().lower()
        if text in THEME_COLORS:
            return THEME_COLORS[text]
        if len(text) == 7 and text.startswith('#'):
            try:
                return int(text[1:], 16)
            except ValueError:
                pass
    place = sorted(every).index(entity) if entity in every else 0
    return PALETTE[place % len(PALETTE)]


def moment(value, tz):
    """(datetime in tz, all_day) of Home Assistant's start or end: a date alone is a whole day, a datetime carries its
    own zone (Google keeps the event's), turned into Home Assistant's."""
    if isinstance(value, dict):
        value = value.get('dateTime') or value.get('date')
    if not isinstance(value, str) or not value:
        return None, False
    if len(value) == 10:
        try:
            d = date.fromisoformat(value)
        except ValueError:
            return None, False
        return datetime.combine(d, day_time(0, 0), tzinfo=tz), True
    try:
        moment_ = datetime.fromisoformat(value.replace('Z', '+00:00'))
    except ValueError:
        return None, False
    if moment_.tzinfo is None:
        moment_ = moment_.replace(tzinfo=tz)
    return moment_.astimezone(tz) if tz else moment_, False


def plain(text, limit):
    """A text the screen sends back to Home Assistant as it got it (what a booking is called), on one line and cut."""
    return drawn_text.cut(str(text or '').replace('\n', ' ').strip(), limit)


def shown(text):
    """A text of an event on one line, as the screen being written for can draw it (drawn_text.drawable): an emoji in
    a title is its icon where the screen draws one ("🎂 Anna" on a birthdays calendar), and is left out elsewhere."""
    return drawn_text.drawable(str(text or '').replace('\n', ' ').strip()).strip()


def short(text, limit):
    return drawn_text.cut(shown(text), limit)


def cut(text, limit):
    """`text` within `limit` bytes, with an ellipsis where it was cut, so the screen shows that there is more."""
    whole = shown(text)
    if len(whole.encode('utf-8')) <= limit:
        return whole
    return drawn_text.cut(whole, limit - 3).rstrip() + '…'


def keeps(features, caps):
    """How many events a screen keeps, by its hello: None where its memory is not known (no cap but the budget)."""
    psram = (caps or {}).get('psram_kb')
    if not isinstance(psram, int):
        return None
    if psram > 0:
        return KEEPS_PSRAM
    return KEEPS if FEATURE in (features or ()) else KEEPS_BEFORE


def matches(text, words):
    low = (text or '').lower()
    return any(w.lower() in low for w in words if isinstance(w, str) and w.strip())


def card(tile, fetched, states, entries, tz, now, compact=False, most=None):
    """The `x.cal` of a calendar tile (docs/CALENDAR.md). `fetched`: {entity: [Home Assistant's events]}; `entries`: the
    entity registry by id. `compact`: each event's title and place short, and `a` says the screen may ask for the rest
    (`detail`). `most`: the events the screen keeps (`keeps`), the nearest first."""
    return Card(tile, now.astimezone(tz) if tz else now, compact, most).message(fetched, states, entries)


def said(options, key):
    """The words of a list the tile's options hold."""
    return [word for word in options.get(key) or [] if isinstance(word, str) and word.strip()]


class Choices:
    """What a tile's options let through of an event."""

    def __init__(self, options):
        self.places, self.words, self.hidden = said(options, 'places'), said(options, 'words'), said(options, 'hide_words')
        self.all_day = options.get('all_day', True) is not False
        self.tentative = options.get('tentative', True) is not False
        self.private = options.get('private') is True

    def let_through(self, event, all_day):
        title, place = event.get('summary') or '', event.get('location') or ''
        return (not (self.places and not matches(place, self.places))
                and not (self.words and not matches(title, self.words))
                and not (self.hidden and matches(title, self.hidden))
                and (self.all_day or not all_day)
                and (self.tentative or event.get('status') != 'tentative'))


class Card:
    """A calendar tile's events as the screen counts them, in minutes from today 00:00."""

    def __init__(self, tile, now, compact, most):
        self.tile, self.now, self.compact, self.most = tile, now, compact, most
        self.choices = Choices(tile.get('options') or {})
        self.today, self.ahead = now.date(), ahead_of(tile)
        self.midnight = datetime.combine(self.today, day_time(0, 0), tzinfo=now.tzinfo)
        self.calendars = calendars_of(tile)
        # The month glance: six weeks from the Monday on or before the 1st, a bit a calendar for each day.
        first = self.today.replace(day=1)
        self.glance_start, self.glance = first - timedelta(days=first.weekday()), [0] * 42

    def message(self, fetched, states, entries):
        """Today, the calendars' colours and names, the events its choices let through, how many did not fit, the notes
        of the event of the moment (or the next), and the month glance."""
        rows = self.in_reach(self.rows(fetched))
        focus = self.focus(rows)
        data = {'d': [self.today.year, self.today.month, self.today.day, self.today.weekday()],
                'r': [-self.today.weekday(), self.ahead], 'c': self.names(states, entries),
                'e': [], 'm': 0, 'n': focus['n'] if focus else '', 'g': [(self.glance_start - self.today).days, self.glance]}
        if book := booking(self.tile, states):
            data['b'] = book
        if self.compact:
            data['a'] = 1
        data['e'] = self.that_fit(rows, len(json.dumps(data, separators=(',', ':'))))
        data['m'] = len(rows) - len(data['e'])
        return data

    def minutes(self, at):
        return int((at - self.midnight).total_seconds() // 60)

    def names(self, states, entries):
        every = [entity for entity in states if entity.startswith('calendar.')]
        return [[colour_of(entity, entries.get(entity), every),
                 short(((states.get(entity) or {}).get('attributes') or {}).get('friendly_name') or entity, 32)]
                for entity in self.calendars]

    # ----- The events

    def rows(self, fetched):
        """Every event its choices let through, by when it starts; each marks its days on the month glance."""
        rows = []
        for index, entity in enumerate(self.calendars):
            for event in fetched.get(entity) or []:
                found = moments(event, self.now.tzinfo) if isinstance(event, dict) else None
                if not found or not self.choices.let_through(event, found[2]):
                    continue
                begin, finish, all_day = found
                self.mark_glance(index, begin, finish, all_day)
                flags = (ALL_DAY if all_day else 0) | (TENTATIVE if event.get('status') == 'tentative' else 0) \
                    | (PRIVATE if self.choices.private else 0)
                rows.append({'s': self.minutes(begin), 'e': self.minutes(finish), 'f': flags, 'c': index, **self.texts(event)})
        return sorted(rows, key=lambda row: (row['s'], row['e']))

    def texts(self, event):
        if self.choices.private:
            return {'t': '', 'p': '', 'n': ''}
        title, place = event.get('summary') or '', event.get('location') or ''
        return {'t': cut(title, SHORT_TITLE) if self.compact else short(title, TITLE_BYTES),
                'p': cut(place, SHORT_PLACE) if self.compact else short(place, PLACE_BYTES),
                'n': short(event.get('description') or '', NOTES_BYTES)}

    def mark_glance(self, index, begin, finish, all_day):
        """A bit for this calendar on every day the event touches; one that ends at midnight is not on the day after."""
        day = max(begin.date(), self.glance_start)
        end = finish.date() + timedelta(days=0 if all_day or finish.time() == day_time(0, 0) else 1)
        while day < end and (day - self.glance_start).days < len(self.glance):
            self.glance[(day - self.glance_start).days] |= 1 << index
            day += timedelta(days=1)

    def in_reach(self, rows):
        """The detail list: from the Monday of this week through `ahead` days. Nothing on or ahead in those days: the
        first event after them too, so the card says when the next one is ("Next Wed 4 Nov") instead of only that
        nothing is planned."""
        first, last = -self.today.weekday() * 1440, (self.ahead + 1) * 1440
        near = [row for row in rows if row['e'] > first and row['s'] < last]
        if not any(row['e'] > self.minutes(self.now) for row in near):
            near += [row for row in rows if row['s'] >= last][:1]
        return near

    def focus(self, rows):
        """The event of the moment, or the next."""
        now = self.minutes(self.now)
        running = [row for row in rows if not row['f'] & ALL_DAY and row['s'] <= now < row['e']]
        return next(iter(running + [row for row in rows if row['s'] > now]), None)

    def that_fit(self, rows, size):
        """The events as they go out, within what the message holds (`size`: what it takes already) and the screen keeps.
        Nearest first: the events around now matter most; what does not fit is counted, never silently cut."""
        now, kept = self.minutes(self.now), {}
        nearest = sorted(range(len(rows)), key=lambda i: abs(rows[i]['s'] - now) if rows[i]['e'] > now else 10 ** 9 + now - rows[i]['e'])
        for rank, i in enumerate(nearest):
            if self.most is not None and len(kept) >= self.most:
                break
            row = rows[i]
            item = [row['s'], row['e'], row['f'], row['c'], row['t'], '' if self.compact and rank >= PLACED else row['p']]
            cost = len(json.dumps(item, separators=(',', ':'), ensure_ascii=False).encode('utf-8')) + 1
            if size + cost <= BUDGET:
                kept[i] = item
                size += cost
        return [kept[i] for i in sorted(kept)]


def moments(event, tz):
    """(begin, finish, all_day) of one of Home Assistant's events as the card counts them, or None without a start."""
    begin, all_day = moment(event.get('start'), tz)
    finish, _ = moment(event.get('end'), tz)
    if not begin:
        return None
    if not finish or finish <= begin:
        finish = begin + (timedelta(days=1) if all_day else timedelta(minutes=1))
    return begin, finish, all_day


def detail(tile, fetched, tz, day, cal, start, end):
    """The answer to a tap on a compact event (op `calendar_event`): its whole title, place and notes, found by its
    calendar's place on the card and its minutes from `day` 00:00 (the day the screen calls today); None when it is gone
    or private."""
    options = tile.get('options') or {}
    calendars = calendars_of(tile)
    if options.get('private') is True or not 0 <= cal < len(calendars):
        return None
    midnight = datetime.combine(day, day_time(0, 0), tzinfo=tz)
    for event in fetched.get(calendars[cal]) or []:
        if not isinstance(event, dict):
            continue
        found = moments(event, tz)
        if not found:
            continue
        begin, finish, _ = found
        if int((begin - midnight).total_seconds() // 60) == start and int((finish - midnight).total_seconds() // 60) == end:
            return {'t': cut(event.get('summary'), DETAIL_TITLE), 'p': cut(event.get('location'), DETAIL_PLACE),
                    'n': cut(event.get('description'), DETAIL_NOTES)}
    return None


def booking(tile, states):
    """[calendar, place, title] a room's card books with, or None: only "Status and booking", only a calendar that takes
    new events (Home Assistant's CREATE_EVENT), the tile's own unless another is chosen."""
    options = tile.get('options') or {}
    if options.get('style') != 'room':
        return None
    entity = options.get('book_on') or tile.get('entity') or ''
    if entity == 'none' or not entity.startswith('calendar.'):
        return None
    features = ((states.get(entity) or {}).get('attributes') or {}).get('supported_features') or 0
    if not isinstance(features, int) or not features & CREATE_EVENT:
        return None
    return [entity, plain(options.get('book_place'), BOOK_TEXT), plain(options.get('book_title'), BOOK_TEXT)]


def _texts(value, most, long, start=''):
    return isinstance(value, list) and len(value) <= most and all(
        isinstance(text, str) and len(text) <= long and text.startswith(start) for text in value)


def _whole(value, low, high):
    return isinstance(value, int) and not isinstance(value, bool) and low <= value <= high


def _hours(value):
    return value is None or (isinstance(value, list) and len(value) == 2 and all(_whole(hour, 0, 24) for hour in value)
                             and value[1] - value[0] >= 4)


def _a_calendar(value):
    return isinstance(value, str) and len(value) <= 128 and (value in ('', 'none') or value.startswith('calendar.'))


def _once(value):
    return list(dict.fromkeys(value))


def _words(value):
    return _once(word.strip() for word in value if word.strip())


# A calendar choice: whether a value is one, and its default, which is never kept.
CHOICES = {
    'calendars': (lambda value: _texts(value, MAX_CALENDARS - 1, 128, 'calendar.'), []),
    'places': (lambda value: _texts(value, MAX_WORDS, 48), []),
    'words': (lambda value: _texts(value, MAX_WORDS, 48), []),
    'hide_words': (lambda value: _texts(value, MAX_WORDS, 48), []),
    'all_day': (lambda value: isinstance(value, bool), True),
    'tentative': (lambda value: isinstance(value, bool), True),
    'private': (lambda value: isinstance(value, bool), False),
    'ahead': (lambda value: _whole(value, 1, AHEAD_MAX), AHEAD_DEFAULT),
    'style': (lambda value: value in STYLES, STYLES[0]),
    'soon': (lambda value: _whole(value, 0, 120), 0),
    'start_view': (lambda value: value in START_VIEWS, START_VIEWS[0]),
    'week_start': (lambda value: value in WEEK_STARTS, WEEK_STARTS[0]),
    'hours': (_hours, None),
    'week_numbers': (lambda value: isinstance(value, bool), False),
    'book_on': (_a_calendar, ''),
    'book_place': (lambda value: isinstance(value, str) and len(value) <= BOOK_TEXT, ''),
    'book_title': (lambda value: isinstance(value, str) and len(value) <= BOOK_TEXT, ''),
}
TIDY = {'calendars': _once, 'places': _words, 'words': _words, 'hide_words': _words, 'book_place': str.strip, 'book_title': str.strip}


def validate(options):
    """The calendar choices of a tile's options, checked and without defaults; ValueError(key) on a wrong one."""
    out = dict(options)
    for key, (is_one, default) in CHOICES.items():
        if key not in out:
            continue
        if not is_one(out[key]):
            raise ValueError(key)
        out[key] = TIDY.get(key, lambda value: value)(out[key])
        if out[key] == default:
            del out[key]
    return out


KEYS = OWN + ('style', 'soon', 'start_view', 'week_start', 'hours', 'week_numbers')
