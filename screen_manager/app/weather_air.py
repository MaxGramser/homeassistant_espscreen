"""What the sky of a weather tile is drawn from (docs/SCENES.md): the numbers beside Home Assistant's condition.

Home Assistant has fifteen conditions (homeassistant/components/weather/const.py), so its integrations call a drizzle and
steady rain both `rainy`, a flurry and a blizzard both `snowy`. The numbers tell them apart, and every integration has some
of them: the clouds, the wind and its gusts and the UV index on the entity, the rain of this hour in its hourly forecast.
`of` puts them in one set of units, so the screen needs no table of them; what an integration does not say is left out.
"""
import math
from datetime import datetime, timedelta, timezone

# Home Assistant's units of a wind speed (UnitOfSpeed), in metres a second.
SPEEDS = {'m/s': 1, 'km/h': 1 / 3.6, 'mph': 0.44704, 'kn': 0.514444, 'ft/s': 0.3048, 'in/s': 0.0254, 'mm/s': 0.001}
# What a gust counts for: it is the top of the wind, and the clouds go with what blows on average.
GUST = 0.75


def number(value):
    return float(value) if isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value) else None


def speed(value, unit):
    """A wind speed in metres a second, or None."""
    value = number(value)
    if value is None:
        return None
    if unit == 'Beaufort':
        return 0.836 * max(0.0, value) ** 1.5
    return value * SPEEDS[unit] if unit in SPEEDS else None


def moment(entry):
    try:
        when = datetime.fromisoformat(str(entry.get('datetime')).replace('Z', '+00:00'))
    except (AttributeError, TypeError, ValueError):
        return None
    return when if when.tzinfo else when.replace(tzinfo=timezone.utc)


def rain(hourly, unit, now):
    """The rain of this hour in mm, from the hourly forecast; None where it says none. A forecast in steps of three hours
    counts a third of its step."""
    entries = sorted(((when, entry) for entry in hourly or [] if (when := moment(entry))), key=lambda pair: pair[0])
    for at, (when, entry) in enumerate(entries):
        step = entries[at + 1][0] - when if at + 1 < len(entries) else timedelta(hours=1)
        if not when <= now < when + step or not timedelta(0) < step <= timedelta(hours=6):
            continue
        amount = number(entry.get('precipitation'))
        if amount is None:
            return None
        return amount * (25.4 if unit == 'in' else 1) / max(1.0, step.total_seconds() / 3600)
    return None


def of(attributes, hourly=None, now=None):
    """{r: rain mm/h, c: clouds %, w: wind m/s, b: where it comes from in degrees, u: UV index, t: degrees Celsius}."""
    attributes = attributes or {}
    unit = attributes.get('wind_speed_unit')
    wind, gust = speed(attributes.get('wind_speed'), unit), speed(attributes.get('wind_gust_speed'), unit)
    winds = [value for value in (wind, None if gust is None else gust * GUST) if value is not None]
    heat = number(attributes.get('temperature'))
    if heat is not None and attributes.get('temperature_unit') == '°F':
        heat = (heat - 32) / 1.8
    found = {'r': rain(hourly, attributes.get('precipitation_unit'), now or datetime.now(timezone.utc)),
             'c': number(attributes.get('cloud_coverage')), 'w': max(winds) if winds else None,
             'b': number(attributes.get('wind_bearing')), 'u': number(attributes.get('uv_index')), 't': heat}
    # Whole numbers where a tenth says nothing, so a breath of wind is no new message.
    places = {'r': 1, 'u': 0, 'c': 0, 'w': 0, 'b': -1, 't': 0}
    return {key: (round(value, places[key]) if places[key] > 0 else int(round(value, places[key]))) for key, value in found.items() if value is not None}
