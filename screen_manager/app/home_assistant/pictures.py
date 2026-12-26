"""Pictures through Home Assistant: a camera's, a cover, a map's tile, a file of a media source; from which addresses,
and never more than a picture may weigh."""
import asyncio
import ipaddress
import logging
import socket
from pathlib import Path
from urllib.parse import unquote, urljoin, urlsplit

from aiohttp import ClientTimeout

import camera_source
import map_card
import map_tiles
import picture_question
import picture_sources
import plugin_fetch
import saver_photos
import valetudo_map
from core import media_cover, plex_item

LOG = logging.getLogger('screen_manager')

# Home Assistant on the Supervisor's own network, for what its proxy (/core/api) does not pass: a media source's files.
SUPERVISOR_CORE_INFO = 'http://supervisor/core/info'
SUPERVISOR_CORE_HOST = 'homeassistant'

# Home Assistant's own media folder, mounted here to read only (config.yaml), and the address its files have there.
MEDIA_FOLDER = Path('/media')
MEDIA_FOLDER_PATH = '/media/local/'


def folder_file(path, limit):
    """The bytes of a file of Home Assistant's own media folder by the path of its address, or None when it is not one, is
    not here, or leads out of the folder (a link in it too): Home Assistant serves it then."""
    if not path.startswith(MEDIA_FOLDER_PATH):
        return None
    try:
        root = MEDIA_FOLDER.resolve()
        file = (root / unquote(path[len(MEDIA_FOLDER_PATH):]).lstrip('/')).resolve()
        if not file.is_relative_to(root) or not file.is_file():
            return None
        with file.open('rb') as opened:
            raw = opened.read(limit + 1)
    except (OSError, ValueError):
        return None
    if len(raw) > limit:
        raise ValueError('picture too large')
    return raw


class Pictures:
    @staticmethod
    async def _is_private_host(host):
        """Whether a host should be blocked for remote media requests; Home Assistant's own media proxies are allowed.
        A name is looked up through the event loop (app 0.4.15), so a slow DNS server holds up this picture only."""
        if not host or host == 'localhost':
            return True
        try:
            ip = ipaddress.ip_address(host)
            return ip.is_private or ip.is_loopback or ip.is_link_local or ip.is_multicast or ip.is_unspecified
        except ValueError:
            try:
                for family, _, _, _, sockaddr in await asyncio.get_running_loop().getaddrinfo(host, None):
                    addr = sockaddr[0]
                    if addr and addr != 'localhost':
                        ip = ipaddress.ip_address(addr)
                        if ip.is_private or ip.is_loopback or ip.is_link_local or ip.is_multicast or ip.is_unspecified:
                            return True
            except (socket.gaierror, OSError, TypeError, ValueError):
                return True
        return False

    @staticmethod
    async def _allow_media_url(url):
        """Only accept local Home Assistant routes or non-private remote URLs with a clear scheme."""
        parsed = urlsplit(url)
        if parsed.scheme not in ('http', 'https'):
            return False
        host = (parsed.hostname or '').lower()
        if not host:
            return False
        if parsed.hostname and host in ('localhost', '127.0.0.1', '::1'):
            return False
        if await Pictures._is_private_host(host):
            return False
        return True

    # ----- pictures from Home Assistant (docs/PICTURES.md): one way to read them -----
    # The most bytes one picture may be, by what it is: a camera's snapshot or a player's cover, an entity's own picture
    # (a person's), a thumbnail of a player's library, a photo of the screensaver's folder.
    PICTURE_LIMITS = {'snapshot': 8 * 1024 * 1024, 'entity': 4 * 1024 * 1024, 'thumbnail': 2 * 1024 * 1024,
                      'photo': saver_photos.MAX_PHOTO_BYTES}

    # How many times a public picture may move before it counts as gone.
    PICTURE_MOVES = 3

    async def picture_bytes(self, url, headers, kind, timeout=None, **options):
        """The bytes at `url`, never more than the limit of its `kind` (PICTURE_LIMITS). One of Home Assistant's own
        (sent with the token) never follows a redirect (GitHub #77); a public one follows it to another public address,
        checked as the first was (_allow_media_url), a few times at most (GitHub #552: a station's logo that moved to
        another host). A redirect not followed is no picture, never its page handed on as one."""
        limit = self.PICTURE_LIMITS[kind]
        for _move in range(self.PICTURE_MOVES + 1):
            async with self.session.get(url, headers=headers, timeout=ClientTimeout(total=timeout or picture_sources.FETCH_SECONDS),
                                        allow_redirects=False, **options) as response:
                if 300 <= response.status < 400:
                    location = response.headers.get('Location')
                    target = urljoin(url, location) if location else ''
                    if 'Authorization' in headers or not target or not await self._allow_media_url(target):
                        raise ValueError('picture moved')
                    url = target
                    continue
                response.raise_for_status()
                if (response.content_length or 0) > limit:
                    raise ValueError('picture too large')
                raw = bytearray()
                async for chunk in response.content.iter_chunked(65536):
                    raw += chunk
                    if len(raw) > limit:
                        raise ValueError('picture too large')
                return bytes(raw)
        raise ValueError('picture moved too often')

    async def picture_address(self, address, allowed, what='picture'):
        """(url, headers) of a picture's address: a path of Home Assistant's own that `allowed(path)` takes, with the
        app's token, or a public address on the internet without it (never a private one, _allow_media_url). Any other
        address raises: never a redirect, never a path out of what is allowed (app 0.4.15, GitHub #77, thanks
        @EmanueleBenedettini)."""
        root = self.base[:-4] if self.base.endswith('/api') else self.base
        if address.startswith('/'):
            parsed = urlsplit(address)
            if parsed.netloc or '..' in parsed.path or address.startswith('//') or not allowed(parsed.path):
                raise ValueError(f'unsafe {what} address')
            return f'{root}{address}', {'Authorization': 'Bearer ' + self.token}
        if address.startswith(('http://', 'https://')):
            if not await self._allow_media_url(address):
                raise ValueError(f'unsafe {what} address')
            # A User-Agent that names the app and where to find it: Wikimedia and others refuse a library's own (GitHub #552).
            return address, {'User-Agent': plugin_fetch.USER_AGENT}
        raise ValueError(f'unknown {what} address')

    def camera_streams(self, entity):
        """Whether a camera has a stream of its own (CameraEntityFeature.STREAM): an RTSP camera, not a snapshot one."""
        features = ((self.states.get(entity) or {}).get('attributes') or {}).get('supported_features') or 0
        try:
            return bool(int(features) & camera_source.STREAM_FEATURE)
        except (TypeError, ValueError):
            return False

    async def camera_image(self, entity):
        """The picture of a camera or image entity as Home Assistant hands it to its own frontend."""
        path = 'camera_proxy' if entity.startswith('camera.') else 'image_proxy'
        raw = await self.picture_bytes(f'{self.base}/{path}/{entity}', {'Authorization': 'Bearer ' + self.token}, 'snapshot')
        # A Valetudo robot's map camera hands out a placeholder with the map inside: the app draws that map, once per map.
        return await valetudo_map.prepared(raw)

    def media_picture(self, entity):
        """The address of a media player's cover as its state carries it right now (core.media_cover: Home Assistant's
        own proxy first), or '' without one."""
        return media_cover(self.states.get(entity, {}).get('attributes', {}))

    async def map_tile(self, z, x, y):
        """One vector tile of Home Assistant's own map (`map_tiles`, app 0.4.33): a zoom and two whole numbers, never a
        name or an entity, through Home Assistant, which fetches it from OpenStreetMap with its own identification."""
        if any(type(n) is not int for n in (z, x, y)) or not 0 <= z <= map_card.VECTOR_MAX_ZOOM or \
                not 0 <= x < (1 << z) or not 0 <= y < (1 << z):
            raise ValueError('a tile outside the map')
        async with self.session.get(f'{self.base}{map_tiles.PATH}/{z}/{x}/{y}.mvt',
                                    headers={'Authorization': 'Bearer ' + self.token},
                                    timeout=ClientTimeout(total=map_tiles.FETCH_SECONDS), allow_redirects=False) as response:
            response.raise_for_status()
            raw = bytearray()
            async for chunk in response.content.iter_chunked(65536):
                raw += chunk
                if len(raw) > map_tiles.MAX_TILE_BYTES:
                    raise ValueError('tile too large')
            return bytes(raw)

    async def entity_picture(self, picture):
        """An entity's own picture (`entity_picture`: a person's for a marker on a map, app 0.4.36, and a plugin's place
        of an entity), from where Home Assistant's own frontend takes it: one of Home Assistant's own pictures
        (picture_question.HA_PICTURES), or a public address on the internet."""
        url, headers = await self.picture_address(picture, lambda path: path.startswith(picture_question.HA_PICTURES))
        return await self.picture_bytes(url, headers, 'entity')

    async def media_image(self, entity):
        """The cover of a media player (app 0.2.77): Home Assistant's proxy for that very player, which fetches the
        picture itself wherever it lies, or a public address on the internet (core.media_cover takes the proxy first)."""
        picture = self.media_picture(entity)
        if not picture:
            raise ValueError('no picture')
        url, headers = await self.picture_address(picture, lambda path: path == f'/api/media_player_proxy/{entity}')
        return await self.picture_bytes(url, headers, 'snapshot')

    async def media_file(self, address):
        """A photo of the screensaver's folder (saver_photos.py), at the address Home Assistant's own
        `media_source/resolve_media` named for it: a path of Home Assistant (/media/..., an integration's own view such as
        Immich's) with the app's token, or a public address on the internet."""
        url, headers = await self.picture_address(address, lambda path: True, 'photo')
        options = {}
        parsed = urlsplit(address)
        # Under the Supervisor its proxy passes /api/ alone, and a media source serves its files elsewhere
        # (/media/local/..., /immich/...): the photo comes from Home Assistant itself, at the internal address it names,
        # by the signature resolve_media gave the path (`authSig`), with no token of the app's. A file of its own media
        # folder is read from that folder: a Home Assistant that asks every visitor for a certificate (mutual TLS)
        # refuses the app at its address (GitHub #613).
        if address.startswith('/') and self.base == 'http://supervisor/core/api' and not parsed.path.startswith('/api/'):
            if 'authSig=' not in (parsed.query or ''):
                raise ValueError('Home Assistant gave this photo no signature')
            raw = await asyncio.to_thread(folder_file, parsed.path, self.PICTURE_LIMITS['photo'])
            if raw is not None:
                return raw
            direct = await self.internal_url()
            url, headers = f'{direct}{address}', {}
            # A home on https with its own certificate: the request carries no secret (the signature is the photo's own,
            # from Home Assistant), so the certificate is not checked here, as a browser in the house would need telling to.
            if direct.startswith('https://'):
                options['ssl'] = False
        return await self.picture_bytes(url, headers, 'photo', timeout=saver_photos.FETCH_SECONDS, **options)

    async def internal_url(self):
        """Home Assistant's own internal address (websocket network/url, its Network settings), without a trailing slash,
        kept once Home Assistant names one. When it names none, or the question fails, Home Assistant's address on the
        Supervisor's own network (core_address, GitHub #496), and the question is asked again the next time."""
        if getattr(self, '_internal_url', None):
            return self._internal_url
        try:
            urls = await self.request('network/url')
            internal = str((urls or {}).get('internal') or '').rstrip('/')
        except Exception:  # noqa: BLE001 - an older Home Assistant, or no rights: the Supervisor's address
            internal = ''
        if internal:
            self._internal_url = internal
            return internal
        return await self.core_address()

    async def core_address(self):
        """Where an app reaches Home Assistant on the Supervisor's own network: the host `homeassistant`, on the port and
        scheme the Supervisor names for it (/core/info, which needs no role), kept once it answered; port 8123 on http
        while it does not."""
        if getattr(self, '_core_address', None):
            return self._core_address
        try:
            async with self.session.get(SUPERVISOR_CORE_INFO, headers={'Authorization': 'Bearer ' + self.token},
                                        timeout=ClientTimeout(total=10)) as response:
                response.raise_for_status()
                data = (await response.json()).get('data') or {}
            port = int(data.get('port') or 8123)
            if not 0 < port < 65536:
                raise ValueError('no port')
            self._core_address = f"{'https' if data.get('ssl') is True else 'http'}://{SUPERVISOR_CORE_HOST}:{port}"
            return self._core_address
        except Exception as error:  # noqa: BLE001 - Home Assistant's default address, and the Supervisor asked again next time
            LOG.info('Home Assistant\'s address from the Supervisor could not be read (%s); trying port 8123', type(error).__name__)
            return f'http://{SUPERVISOR_CORE_HOST}:8123'

    async def browse_image(self, entity, picture):
        """A thumbnail of a player's library (app 0.4.42): Home Assistant's proxy for that player's library (Sonos, Music
        Assistant), its proxy for a Plex item (core.plex_picture), or a public address on the internet (Spotify's)."""
        prefix = f'/api/media_player_proxy/{entity}/browse_media/'
        plex = plex_item(picture)
        url, headers = await self.picture_address(picture, lambda path: path.startswith(prefix) or plex is not None)
        try:
            return await self.picture_bytes(url, headers, 'thumbnail')
        except Exception:
            if plex is None:
                raise
        # Home Assistant knows a Plex picture only once the item was browsed since it started: ask for the item, whose
        # kind Plex reads from the number itself, and then for the picture once more.
        await self.call_answer('media_player', 'browse_media',
                               {'entity_id': entity, 'media_content_type': 'music', 'media_content_id': plex})
        return await self.picture_bytes(url, headers, 'thumbnail')
