"""What a player's tile says beyond its state: the track, how far it is, and the mark of its cover."""
import hashlib
import math
import re
from urllib.parse import parse_qsl, urlencode, urlsplit, urlunsplit

from core.moments import epoch
from drawn_text import words

SIGNATURES = frozenset(('token', 'authSig'))
PLEX_ITEM = re.compile(r'plex://([0-9A-Za-z_-]+)/([0-9]+)(?:\?.*)?')
PLEX_PICTURE = re.compile(r'/api/plex_image_proxy/([0-9A-Za-z_-]+)/([0-9]+)')


def unsigned(address):
    """An address of Home Assistant without the signature in its query (`token`, `authSig`), the rest of the query
    as it was, wherever the signature stood (GitHub #456: Lyrion's `?token=...&media_image_id=...`)."""
    parts = urlsplit(address)
    query = [(key, value) for key, value in parse_qsl(parts.query, keep_blank_values=True) if key not in SIGNATURES]
    return urlunsplit(parts._replace(query=urlencode(query)))


def plex_picture(content_id):
    """Home Assistant's own address for the picture of a Plex item (`plex://<server>/<number>`, also the one a Sonos
    plays), or None for anything else. To an app at home Home Assistant hands out the Plex server's own address instead:
    one in the house, which this app never fetches from, with the owner's Plex token in it (GitHub #610)."""
    found = PLEX_ITEM.fullmatch(content_id) if isinstance(content_id, str) else None
    return f'/api/plex_image_proxy/{found[1]}/{found[2]}' if found else None


def plex_item(picture):
    """The content id behind an address of plex_picture, or None."""
    found = PLEX_PICTURE.fullmatch(picture) if isinstance(picture, str) else None
    return f'plex://{found[1]}/{found[2]}' if found else None


def media_cover(attrs):
    """The address a media player's cover is fetched from, or '' without one. Home Assistant's own proxy for the player
    (`entity_picture_local`) goes first (app 0.4.15, GitHub #77): a player whose picture lies elsewhere, on the internet
    or on a server in the house, hands out that address as `entity_picture` and the proxy beside it, and through the
    proxy Home Assistant fetches the picture itself, so this app only ever talks to Home Assistant."""
    for name in ('entity_picture_local', 'entity_picture'):
        picture = attrs.get(name)
        if isinstance(picture, str) and picture:
            return picture
    return ''


def media_by(attrs):
    """Who a track is by, or what a film's episode is of: the artist, else the series with its season and episode ("Slow
    Horses · S2 E4")."""
    said = lambda name: value.strip() if isinstance(value := attrs.get(name), str) else ''
    if said('media_artist') or not said('media_series_title'):
        return said('media_artist')
    number = lambda name: str(value).strip() if isinstance(value := attrs.get(name), (str, int)) and str(value).strip().isdigit() else ''
    place = ' '.join(letter + number(name) for letter, name in (('S', 'media_season'), ('E', 'media_episode')) if number(name))
    return ' · '.join(part for part in (said('media_series_title'), place) if part)


def media_extras(attrs):
    """The media card (app 0.2.77, firmware 0.2.64+): the artist and the album, the track's length and where it was
    when Home Assistant last said so (seconds; that moment as an epoch), and a short mark of the cover picture. The
    mark changes with the picture and says nothing else: the screen asks the app for the picture itself."""
    result = {}
    for key, value in (('artist', media_by(attrs)), ('album', attrs.get('media_album_name'))):
        if isinstance(value, str) and value.strip():
            result[key] = words(value.strip(), 80)
    for key, name in (('dur', 'media_duration'), ('pos', 'media_position')):
        value = attrs.get(name)
        if isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value) and 0 <= value <= 10_000_000:
            if key == 'dur' and value <= 0:
                continue
            result[key] = int(value)
    at = epoch(attrs.get('media_position_updated_at'))
    if at is not None:
        result['at'] = at
    picture = media_cover(attrs)
    if picture:
        # Without Home Assistant's access token (app 0.3.7): it changes every few minutes on its own while the picture
        # stays, and each new token made every screen fetch the same cover again. The link's `cache` part is the
        # picture's own hash, so the mark still changes with the picture.
        stable = unsigned(picture)
        result['pic'] = hashlib.sha1(stable.encode()).hexdigest()[:10]
    return result or None
