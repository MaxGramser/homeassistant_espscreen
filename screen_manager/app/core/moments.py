"""A moment of Home Assistant's, an ISO timestamp, as a screen gets it. tests/test_ha_words.py"""
from datetime import datetime, timezone


def moment_of(value):
    """The moment, UTC when it names no zone; None when it is none."""
    try:
        moment = datetime.fromisoformat(str(value).replace('Z', '+00:00'))
    except (ValueError, TypeError):
        return None
    return moment if moment.tzinfo else moment.replace(tzinfo=timezone.utc)


def local_clock(value, tz):
    """HH:MM in the home's time zone for an ISO timestamp; '' when unusable."""
    moment = moment_of(value)
    return moment.astimezone(tz or timezone.utc).strftime('%H:%M') if moment else ''


def epoch(value):
    """Unix time of an ISO timestamp (a scene's state, a script's last_triggered); None when unusable."""
    moment = moment_of(value)
    return int(moment.timestamp()) if moment else None
