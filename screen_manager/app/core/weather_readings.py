"""What a weather tile says beyond its state: the days and the hours ahead, and the sky outside (docs/SCENES.md)."""
from datetime import datetime, timedelta, timezone
import math

import catalogue
import weather_air
from core.moments import local_clock
from drawn_text import short
from i18n import screen_t

# The forecasts a weather card asks for, each with Home Assistant's feature bit for it (catalogue/_ha.json).
FORECAST_BITS = (('daily', catalogue.bits('weather', 'FORECAST_DAILY')), ('hourly', catalogue.bits('weather', 'FORECAST_HOURLY')))


def forecast_kinds(attributes):
    """The forecasts a weather entity offers, from its supported_features (WeatherEntityFeature FORECAST_DAILY and
    FORECAST_HOURLY, through the tile catalogue). Asking for one it lacks makes Home Assistant log an error; an entity
    that reports no features (unavailable) is asked for both, as before."""
    features = (attributes or {}).get('supported_features')
    if not isinstance(features, int) or isinstance(features, bool):
        return frozenset(('daily', 'hourly'))
    return frozenset(kind for kind, bit in FORECAST_BITS if features & bit)


def forecast_number(entry, name):
    value = entry.get(name)
    return round(value, 1) if isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value) else None


def forecast_time(entry, tz):
    try:
        return datetime.fromisoformat(str(entry.get('datetime')).replace('Z', '+00:00')).astimezone(tz or timezone.utc)
    except (ValueError, TypeError):
        return None


def measured(entry, names):
    """{key: value} of what a forecast says, by (key, Home Assistant's name) and without what it leaves out."""
    values = ((key, forecast_number(entry, name)) for key, name in names)
    return {key: value for key, value in values if value is not None}


# h/l: high and low; p: chance of rain in %; r: rain in the entity's unit (mm).
DAY = (('h', 'temperature'), ('l', 'templow'), ('p', 'precipitation_probability'), ('r', 'precipitation'))
HOUR = (('h', 'temperature'), ('p', 'precipitation_probability'), ('r', 'precipitation'))
WEEK_HOUR = (('h', 'temperature'), ('r', 'precipitation'))


def coming_days(forecast, tz, week):
    """Five days; seven, each with its weekday (w, Sunday 0), for a screen that draws the week."""
    days = []
    for entry in forecast or []:
        day = forecast_time(entry, tz) if isinstance(entry, dict) else None
        if day is None or len(days) == (7 if week else 5):
            continue
        # The day's short name in the screens' language (app 0.2.90); the list starts on Sunday, Python's week on Monday.
        weekday = (day.weekday() + 1) % 7
        days.append({'d': screen_t(f'screen.date.weekdays_min.{weekday}'), 'c': short(entry.get('condition') or '', 20),
                     **({'w': weekday} if week else {}), **measured(entry, DAY)})
    return days


def coming_hours(hourly, tz, now, week):
    """The next eight hours from now, for the weather card's hourly strip; 48 for a screen that draws the week, each with
    its hour since today's midnight (o) in place of its time and chance."""
    now = now or datetime.now(timezone.utc)
    hours = []
    for entry in hourly or []:
        moment = forecast_time(entry, tz) if isinstance(entry, dict) else None
        # The running hour still counts: an entry stays until its hour has passed.
        if moment is None or moment < now - timedelta(minutes=59) or len(hours) == (48 if week else 8):
            continue
        condition = short(entry.get('condition') or '', 20)
        if week:
            midnight = now.astimezone(moment.tzinfo).replace(hour=0, minute=0, second=0, microsecond=0)
            hours.append({'o': int((moment - midnight).total_seconds() // 3600), 'c': condition, **measured(entry, WEEK_HOUR)})
        else:
            hours.append({'t': moment.strftime('%H:%M'), 'c': condition, **measured(entry, HOUR)})
    return hours


def daylight(states, tz):
    """Today's sunrise and sunset from Home Assistant's sun, read as the sun's own tile reads them; '' for what it lacks."""
    sun = states.get('sun.sun', {}).get('attributes', {})
    return {'rise': local_clock(sun.get('next_rising'), tz), 'set': local_clock(sun.get('next_setting'), tz)}


def weather_extras(tile, states, forecast, hourly, tz, now, week):
    result = {}
    if (tile.get('options') or {}).get('display') == 'sky':
        # The sky of a weather tile is the one outside (docs/SCENES.md): by day, at dusk or at night, as a cover's window.
        light = daylight(states, tz)
        if all(light.values()):
            result.update(light)
        # How hard it rains, how it blows and what is covered: the condition alone does not say (weather_air.py).
        attrs = states.get(tile['entity'], {}).get('attributes', {})
        if air := weather_air.of(attrs, hourly, now):
            result['air'] = air
    if days := coming_days(forecast, tz, week):
        result['days'] = days
    if hours := coming_hours(hourly, tz, now, week):
        result['hours'] = hours
    return result or None
