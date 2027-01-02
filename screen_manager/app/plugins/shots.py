"""The pictures of a plugin in the store: a cover without words and up to six screens that run it.

The plugins repository makes them for every release its index lists (its tools/build_shots.py, on GitHub: the real
firmware of each screen with the plugin in it) and publishes them on its branch `shots`:

    shots/index.json                    {"format": 1, "plugins": {"<id>": {"<version>": {"cover": file, "shots": [file]}}}}
    shots/<id>-<version>/<file>.webp    a file is {"file", "width", "height", "bytes", "sha256"}, a shot's has "kind", "theme"

The app reads the list with the index, hands the editor an address of its own for each picture (the editor's img-src is
'self'), fetches one when an editor first asks for it, takes it only when it is the file the list names, and keeps it. A
plugin without them keeps its maker's store.png, and one without that its icon."""
import asyncio
import hashlib
import logging
import re
import time

from plugins.known import INDEX_TTL, read_whole

LOG = logging.getLogger('plugins')

SHOTS_URL = 'https://raw.githubusercontent.com/MaxGramser/tessera-plugins/shots/shots/{name}'
SHOTS_LIST_MAX = 2 * 1024 * 1024
SHOT_MAX = 400 * 1024
SHOT_SIDE = 1600
SHOTS_MOST = 6
SHOTS = 'shots'
SHOT_FILE = re.compile(r'(?:cover|[1-9])\.webp')
KINDS = ('tiles', 'page', 'card', 'saver', 'column', 'bar', 'settings')


def whole(value, most):
    return isinstance(value, int) and not isinstance(value, bool) and 0 < value <= most


def taken(item):
    """A file of the list as the app uses it, or None for anything else than a picture it takes."""
    if not isinstance(item, dict) or not SHOT_FILE.fullmatch(str(item.get('file'))) \
            or not re.fullmatch(r'[0-9a-f]{64}', str(item.get('sha256'))) or not whole(item.get('bytes'), SHOT_MAX) \
            or not whole(item.get('width'), SHOT_SIDE) or not whole(item.get('height'), SHOT_SIDE):
        return None
    return {'file': item['file'], 'width': item['width'], 'height': item['height'], 'bytes': item['bytes'], 'sha256': item['sha256'],
            'kind': item['kind'] if item.get('kind') in KINDS else 'tiles', 'theme': 'dark' if item.get('theme') == 'dark' else 'light'}


def read_list(data):
    """{(id, version): {"cover": file or None, "shots": [file]}} of the published list; what does not read is left out."""
    plugins = data.get('plugins') if isinstance(data, dict) and data.get('format') == 1 else None
    found = {}
    for plugin, versions in (plugins.items() if isinstance(plugins, dict) else ()):
        for version, about in (versions.items() if isinstance(versions, dict) else ()):
            if not isinstance(about, dict):
                continue
            shots = about.get('shots') if isinstance(about.get('shots'), list) else []
            kept = {'cover': taken(about.get('cover')), 'shots': [s for s in map(taken, shots[:SHOTS_MOST]) if s]}
            if kept['cover'] or kept['shots']:
                found[(plugin, version)] = kept
    return found


class Shots:
    async def refresh_shots(self):
        """The list of published pictures, with the index, at most every INDEX_TTL; the last one stays offline."""
        kept = self.shots
        if kept['checked'] and time.monotonic() - kept['checked'] < INDEX_TTL:
            return
        kept['checked'] = time.monotonic()
        data = await self._read_repository_file(SHOTS_URL.format(name='index.json'), kept, SHOTS_LIST_MAX)
        if isinstance(data, dict) and data.get('format') == 1:
            kept['files'] = read_list(data)

    def shots_of(self, entry):
        """A plugin's pictures for the editor: {"cover": {url, width, height} or None, "shots": [the same, with kind and
        theme]}. Only for a release of the index: a link, a branch or a folder is someone's own code under the same id."""
        found = self.shots['files'].get((entry.id, entry.version)) if entry.source == 'index' else None
        if not found:
            return {'cover': None, 'shots': []}
        view = lambda item: {'url': f'api/plugins/{entry.id}/shots/{item["file"]}?v={item["sha256"][:12]}',
                             'width': item['width'], 'height': item['height']}
        return {'cover': view(found['cover']) if found['cover'] else None,
                'shots': [{**view(item), 'kind': item['kind'], 'theme': item['theme']} for item in found['shots']]}

    async def shot(self, plugin_id, file):
        """The bytes of one picture, or None: kept, or fetched once, and only the bytes the list names."""
        import aiohttp
        entry = self.listed().get(plugin_id)
        about = self.shots['files'].get((plugin_id, entry.version)) if entry is not None and entry.source == 'index' else None
        item = next((one for one in [about['cover'], *about['shots']] if one and one['file'] == file), None) if about else None
        if item is None:
            return None
        kept = self.data / 'images' / SHOTS / f'{plugin_id}-{item["sha256"][:32]}.webp'
        right = lambda body: len(body) == item['bytes'] and hashlib.sha256(body).hexdigest() == item['sha256']
        try:
            if right(body := kept.read_bytes()):
                return body
        except OSError:
            pass
        try:
            if self.http is None or self.http.closed:
                self.http = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=15),
                                                  headers={'User-Agent': self.fetcher.user_agent})
            async with self.http.get(SHOTS_URL.format(name=f'{plugin_id}-{entry.version}/{file}')) as response:
                if response.status != 200:
                    return None
                body = bytes(await read_whole(response, SHOT_MAX))
        except (aiohttp.ClientError, asyncio.TimeoutError, ValueError) as error:
            LOG.info('Plugin %s: picture %s not read (%s)', plugin_id, file, error)
            return None
        if not right(body) or body[:4] != b'RIFF' or body[8:12] != b'WEBP':
            LOG.info('Plugin %s: picture %s is not the file the list names', plugin_id, file)
            return None
        try:
            kept.parent.mkdir(parents=True, exist_ok=True)
            # The pictures of an older release of this plugin go.
            now = {f'{plugin_id}-{one["sha256"][:32]}.webp' for one in [about['cover'], *about['shots']] if one}
            for old in kept.parent.glob(f'{plugin_id}-*.webp'):
                if re.fullmatch(re.escape(plugin_id) + r'-[0-9a-f]{32}\.webp', old.name) and old.name not in now:
                    old.unlink(missing_ok=True)
            kept.write_bytes(body)
        except OSError as error:
            LOG.warning('Plugin %s: picture not kept (%s)', plugin_id, error)
        return body
