"""The Plugins page: a plugin as the editor lists it, with its picture and its README."""
import asyncio
import hashlib
import logging
import re
import time
from pathlib import Path

import core
import plugin_manifest as pm
from plugins.known import GITHUB_LINK, GITHUB_RAW, glyph, read_whole, record_origin, STORE_IMAGE, STORE_IMAGE_MAX

LOG = logging.getLogger('plugins')

STORE_IMAGE_SIZE = (2560, 1440)   # the largest it takes; the tool makes 1280 x 720
PNG_SIGNATURE = b'\x89PNG\r\n\x1a\n'

# The pictures of a plugin's README: a relative path in its markdown, a file of the plugin's own folder. The editor's
# img-src is 'self' as for store.png, so the app fetches them at the plugin's commit and serves them (readme_image).
# Raster pictures only (an SVG can carry script), each under README_IMAGE_MAX and README_IMAGE_SIZE.
README_IMAGE_TYPES = {'.png': 'PNG', '.jpg': 'JPEG', '.jpeg': 'JPEG', '.gif': 'GIF', '.webp': 'WEBP'}
README_IMAGE_MIME = {'PNG': 'image/png', 'JPEG': 'image/jpeg', 'GIF': 'image/gif', 'WEBP': 'image/webp'}
README_IMAGE_MAX = 2 * 1024 * 1024
README_IMAGE_SIZE = (4096, 4096)

# Folders and a file name of the plugin's folder: no segment starts with a dot, so nothing climbs out or reads .git.
README_IMAGE_PATH = re.compile(r'[A-Za-z0-9_-][A-Za-z0-9_.-]*(?:/[A-Za-z0-9_-][A-Za-z0-9_.-]*){0,7}')
README_IMAGE_PATH_MAX = 200

# After a build went on, the screen reboots and says hello again within this many seconds; until then whether it runs
# the plugins just built is not known.
SETTLING = 180


def runs(inbox, record, running, now=None):
    """Whether the screen of `inbox` runs the installed plugin `record` at its version, by the screen's last hello
    (`running`, Plugins.running()): True or False, or None while it cannot be known: the screen has not said (offline,
    or a firmware from before plugins), the record is not active (building, failed), or its build went on a moment ago
    and the screen has not said hello since. False is a plugin that crashed at boot or a firmware built without it."""
    reported = running.get(inbox)
    if reported is None or record.get('state', 'active') != 'active':
        return None
    if (now if now is not None else time.time()) - (record.get('settled') or 0) < SETTLING:
        return None
    return any(item.get('id') == record['id'] and item.get('version') == record.get('version') for item in reported)


def runs_version(inbox, record, running, now=None):
    """The version the screen of `inbox` runs of `record`'s plugin when it is not the one this app built (runs is
    False): a firmware built elsewhere (ESPHome Device Builder, a computer) from another commit or release. None when
    the screen runs this app's version, does not run the plugin at all, or cannot be known."""
    if runs(inbox, record, running, now) is not False:
        return None
    return next((item.get('version') or None for item in running.get(inbox) or [] if item.get('id') == record['id']), None)


def board_name(key):
    """How a person knows a board of boards.yaml: "Waveshare ESP32-P4-86-Panel-ETH-2RO"; the key for one this app lacks."""
    catalog = core.SHAPES.get(key, {}).get('catalog') or {}
    return ' '.join(part for part in (catalog.get('name'), catalog.get('model')) if part) or key


def api_text():
    return f'{pm.PLUGIN_API[0]}.{pm.PLUGIN_API[1]}'


def plugin_entities(entries, states, most=500):
    """The entities of every domain a plugin names (a tile's `entity`, an input of kind entity, a screensaver step of
    an entity, an entity option of a tile) that the editor's own list lacks, for its pickers and its check of tiles whose entity is gone: that list
    has the domains Tessera draws tiles for and the top bar's (core.discover), and a plugin may add one it does not (a
    plant, GitHub #262). Those the editor has stay out, so the `most` here go to the plugins' own domains alone."""
    entries = list(entries)
    domains = {d for entry in entries for tile in entry.manifest['tiles'] for d in tile['domains']}
    domains |= {d for entry in entries for item in entry.manifest['inputs'] for d in item['domains']}
    domains |= {d for entry in entries for saver in entry.manifest.get('savers', []) for d in saver.get('domains', [])}
    domains |= {d for entry in entries for tile in entry.manifest['tiles'] for option in tile.get('options', [])
                if option.get('kind') == 'entity' for d in option.get('domains', [])}
    domains -= core.DOMAINS | core.HEADER_ONLY_DOMAINS
    return sorted(({'id': eid, 'name': (state.get('attributes') or {}).get('friendly_name') or eid}
                   for eid, state in states.items() if isinstance(eid, str) and eid.split('.')[0] in domains),
                  key=lambda e: e['name'].lower())[:most]


def entity_facts(entries, states, registry, devices, most=2000):
    """(facts, devices): what the editor needs to offer the entities an entity option is for (plugin API 0.26,
    `device_class` and `matches`) and to fill a tile's options from one device (`from_device`). `facts` holds, for every
    entity that fits such an option of a plugin the app knows (pm.entity_fits) and no other, what the rule and the pick
    among a device's entities read: {entity id: {device, via, device_class, translation_key, disabled, category}}, a field
    only where it says something (`via`: the device its own hangs under, a filament changer's printer). `devices` names the devices those entities belong to, {device id: name}. Both are
    empty while no plugin has such an option, so a home's hundreds of sensors never travel for nothing."""
    options = [option for entry in entries for tile in entry.manifest['tiles'] for option in tile.get('options', [])
               if option.get('kind') == 'entity' and (option.get('device_class') or option.get('matches'))]
    if not options:
        return {}, {}
    registered = {item['entity_id']: item for item in registry or []
                  if isinstance(item, dict) and isinstance(item.get('entity_id'), str)}
    under = {device['id']: device.get('via_device_id') for device in devices or [] if isinstance(device, dict) and device.get('id')}
    facts = {}
    for eid in sorted({*registered, *(eid for eid in states if isinstance(eid, str))}):
        item = registered.get(eid, {})
        attributes = (states.get(eid) or {}).get('attributes') or {}
        # The device class as Home Assistant shows it: the state's, and for an entity without a state (a disabled one)
        # what its registry entry says.
        device_class = attributes.get('device_class') or item.get('device_class') or item.get('original_device_class')
        key = item.get('translation_key')
        if not any(pm.entity_fits(option, eid, device_class, key) for option in options):
            continue
        fact = {'device': item.get('device_id'), 'via': under.get(item.get('device_id')), 'device_class': device_class, 'translation_key': key,
                'disabled': bool(item.get('disabled_by')), 'category': item.get('entity_category')}
        facts[eid] = {name: value for name, value in fact.items() if value and isinstance(value, (str, bool))}
        if len(facts) >= most:
            break
    used = {fact[name] for fact in facts.values() for name in ('device', 'via') if fact.get(name)}
    names = {device['id']: str(device.get('name_by_user') or device.get('name') or '')
             for device in devices or [] if isinstance(device, dict) and device.get('id') in used}
    return facts, names


def store_image_ok(body):
    """Whether `body` is a PNG the Plugins page takes: the signature, a header Pillow reads, and at most STORE_IMAGE_SIZE.
    Only the header is read, so a picture that claims an enormous size is refused before anything is decoded."""
    if not body or len(body) > STORE_IMAGE_MAX or not body.startswith(PNG_SIGNATURE):
        return False
    try:
        from io import BytesIO
        from PIL import Image
        with Image.open(BytesIO(body)) as image:
            width, height = image.size
            return image.format == 'PNG' and 0 < width <= STORE_IMAGE_SIZE[0] and 0 < height <= STORE_IMAGE_SIZE[1]
    except Exception:
        return False


def readme_image_type(body, kind):
    """The media type of `body` when it is a picture of `kind` (README_IMAGE_TYPES) the README may show, else None: at most
    README_IMAGE_MAX bytes and README_IMAGE_SIZE, as Pillow reads its header (nothing is decoded)."""
    if not body or len(body) > README_IMAGE_MAX:
        return None
    try:
        from io import BytesIO
        from PIL import Image
        with Image.open(BytesIO(body)) as image:
            width, height = image.size
            ok = image.format == kind and 0 < width <= README_IMAGE_SIZE[0] and 0 < height <= README_IMAGE_SIZE[1]
    except Exception:
        return None
    return README_IMAGE_MIME[kind] if ok else None


class StorePage:
    def entities_with(self, domains, attributes):
        """The ids of the entities of `domains` whose attributes include every one of `attributes`, at most 500."""
        states = getattr(self.manager.ha, 'states', {}) or {}
        return sorted(eid for eid, state in states.items()
                      if isinstance(eid, str) and eid.split('.')[0] in domains
                      and all(name in ((state or {}).get('attributes') or {}) for name in attributes))[:500]

    def editor_plugin(self, entry, language='en'):
        manifest = entry.manifest
        words = lambda key: dict(entry.texts.get(key) or {'en': key}) if key else None
        option = lambda o: {**{k: v for k, v in o.items() if k not in ('label', 'hint', 'choices')},
                            'label': words(o['label']), 'hint': words(o.get('hint')),
                            # The heading it stands under (0.26), in words as its label.
                            **({'group': words(o['group'])} if o.get('group') else {}),
                            **({'choices': [{'value': c['value'], 'label': words(c['label'])} for c in o['choices']]}
                               if o.get('choices') else {})}
        return {
            'id': entry.id, 'name': words('name'), 'summary': words('summary'),
            'icon': glyph(manifest['icon']), 'maintainer': manifest['maintainer'], 'tessera': entry.label == 'tessera',
            'version': entry.version, 'repo': entry.link(), 'ref': entry.ref, 'license': manifest['license'],
            # Which plugin of this id (an origin, docs/PLUGINS.md "Which plugin"), the branch a test follows, the day of
            # its release.
            'origin': entry.origin, 'branch': entry.branch, 'date': entry.date,
            # What it adds (read from the manifest), what it is about (the maker's word), and how it is liked.
            'type': pm.plugin_type(manifest), 'topics': manifest['topics'],
            'featured': entry.id in self.index_state['featured'] and entry.source == 'index',
            'likes': self.like_count(entry.id), 'liked': self.liker.liked(entry.id),
            # Its rating (None below three), ratings and homes (stats.json), and this app's own stars for it.
            **(self.numbers(entry.id) if entry.source == 'index' else {}),
            'stars': self.liker.stars(entry.id) if entry.source == 'index' else None,
            'stage': manifest['stage'], 'boards': manifest['boards'],
            'board_names': None if manifest['boards'] == 'any' else [board_name(key) for key in manifest['boards']],
            'requires': {'psram': manifest['requires']['psram'], 'plugins': manifest['requires']['plugins'],
                         'features': manifest['requires']['features'], **({'esphome': manifest['requires']['esphome']}
                                                                          if manifest['requires'].get('esphome') else {})},
            'provides': manifest['provides'], 'flash_kb': manifest['flash_kb'],
            'permissions': {'home_assistant': manifest['permissions']['home_assistant_actions'] + manifest['permissions']['ha_commands'],
                            'network': manifest['permissions']['network'],
                            'read_entities': manifest['permissions']['read_entities']},
            # What its fetches send of this Home Assistant (0.27): per host, per entity option, the attributes.
            'sends': self.sends_of(entry),
            'privacy': manifest.get('privacy'), 'readme': entry.readme, 'changelog': entry.changelog,
            # Its picture for the Plugins page, through the app (store_image), named after its commit so a browser keeps
            # it until the plugin changes.
            'image': self.image_url(entry),
            'languages': pm.complete_languages(manifest, entry.translations),
            'inputs': [{'id': i['id'], 'kind': i['kind'], 'scope': i['scope'], 'label': words(i['label']),
                        'hint': words(i['hint']), 'domains': i['domains']} for i in manifest['inputs']],
            'parts': [{'id': p['id'], 'label': words(p['label']), 'hint': words(p['hint']) or {'en': ''},
                       'flash_kb': p['flash_kb'], 'default': p['default'], 'features': p['features']}
                      for p in manifest['parts']],
            'attributes': manifest['attributes'],
            'tiles': [{'id': tile['id'], 'name': words(tile['name']), 'icon': glyph(tile['icon']),
                       'min': tile['min'], 'max': tile['max'], 'full': tile['full'], 'memory': tile['memory'],
                       'domains': tile['domains'], 'data': tile.get('data'),
                       # The entities the inspector offers when the tile needs certain attributes (`has_attributes`).
                       **({'entities': self.entities_with(tile['domains'], tile['has_attributes'])}
                          if tile.get('has_attributes') else {}),
                       'options': [option(o) for o in tile['options']],
                       # Its entity options can be filled from one device (0.26): the inspector offers the devices.
                       **({'from_device': True} if tile.get('from_device') else {}),
                       # Where on a page it may stand (0.36), where that is not the grid alone.
                       **({'places': tile['places']} if tile.get('places', ['grid']) != ['grid'] else {}),
                       'example': words(tile.get('example')),
                       # As the whole page it can take the page over (0.38), where it can.
                       **({'takeover': True} if tile.get('takeover') else {}),
                       # Places for pictures on the tile (0.10), shown only where the screen has the memory for them.
                       'pictures': tile['pictures']}
                      for tile in manifest['tiles']],
            # Its screensavers (plugin API 0.14): a face of a step or a step of its own, for the Screensaver card.
            'savers': [{'id': saver['id'], 'name': words(saver['name']), 'icon': glyph(saver['icon']), 'step': saver['step'],
                        'pictures': saver['pictures'], 'taps': saver['taps'], 'domains': saver['domains'],
                        'options': [option(o) for o in saver['options']], 'example': words(saver.get('example'))}
                       for saver in manifest.get('savers') or ()],
            'settings': [{'key': s['key'], 'label': words(s['label'])} for s in manifest['settings']],
            'cards': [{'id': c['id'], 'name': words(c['name'])} for c in manifest['cards']],
            'tap_actions': [{'id': a['id'], 'label': words(a['label']), 'domains': a['domains']} for a in manifest['tap_actions']],
            # What it tells automations and does for them (0.35), to read before it is installed.
            'signals': [{'kind': kind, 'label': words(one['label']), 'hint': words(one['hint'])}
                        for kind in ('events', 'actions') for one in manifest.get(kind) or ()],
            'bar_items': [{'id': b['id'], 'label': words(b['label']), 'icon': glyph(b['icon']), 'example': words(b['example'])}
                          for b in manifest['bar_items']],
            'source': entry.source, 'label': entry.label, 'status': entry.status, 'blocked': self.blocked(entry),
            'fits_api': pm.api_fits(manifest['api']), 'api': manifest['api'],
            # What a person agrees to (permissions and attributes), as one fingerprint: an update with another asks again.
            'permission_hash': pm.permission_hash(manifest),
        }

    @staticmethod
    def sends_of(entry):
        """What a plugin's fetches send of the person's Home Assistant, as the editor says it under "What it may do"
        (0.27, pm.sends): [{host, options: [{option, label, attributes}]}], one per host in the manifest's order, the
        option's label in words (of the first tile whose data the fetch is), its attributes in their order."""
        manifest = entry.manifest
        words = lambda key: dict(entry.texts.get(key) or {'en': key}) if key else None
        out = {}
        for item in manifest.get('sends') or pm.sends(manifest):
            host = out.setdefault(item['host'], {'host': item['host'], 'options': []})
            for pair in item['reads']:
                option_id, attribute = pair.split('.', 1)
                place = next((o for o in host['options'] if o['option'] == option_id), None)
                if place is None:
                    spec = next((o for t in manifest['tiles'] if t.get('data') == item['fetch'] for o in t['options']
                                 if o['id'] == option_id), None)
                    place = {'option': option_id, 'label': words(spec['label']) if spec else {'en': option_id},
                             'attributes': []}
                    host['options'].append(place)
                if attribute not in place['attributes']:
                    place['attributes'].append(attribute)
        return list(out.values())

    def image_url(self, entry):
        """The editor's address of a plugin's picture, or None: named after its commit (a folder: the file's time), so a
        new picture is a new address."""
        if not entry.image:
            return None
        version = entry.ref
        if entry.folder is not None:
            try:
                version = int((Path(entry.folder) / STORE_IMAGE).stat().st_mtime)
            except OSError:
                return None
        return f'api/plugins/{entry.id}/image?v={version or 0}'

    async def store_image(self, plugin_id):
        """The PNG of a listed plugin's picture for the Plugins page, or None: from its folder, or fetched from GitHub at
        the plugin's commit and kept under data/images (one per plugin), checked to be a PNG of a size the page takes."""
        entry = self.listed().get(plugin_id)
        if entry is None or not entry.image:
            return None
        if entry.folder is not None:
            try:
                body = (Path(entry.folder) / STORE_IMAGE).read_bytes()
            except OSError:
                return None
            return body if store_image_ok(body) else None
        found = GITHUB_LINK.match(entry.repo or '')
        if not found or not re.fullmatch(r'[0-9a-f]{40}', entry.ref or ''):
            return None
        kept = self.data / 'images' / f'{entry.id}-{entry.ref}.png'
        try:
            return kept.read_bytes()
        except OSError:
            pass
        base = '' if entry.path in ('', '.') else entry.path.strip('/') + '/'
        url = GITHUB_RAW.format(owner=found.group(1), repo=found.group(2), ref=entry.ref, path=base + STORE_IMAGE)
        import aiohttp
        try:
            if self.http is None or self.http.closed:
                self.http = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=15),
                                                  headers={'User-Agent': self.fetcher.user_agent})
            async with self.http.get(url) as response:
                if response.status != 200:
                    return None
                body = bytes(await read_whole(response, STORE_IMAGE_MAX))
        except (aiohttp.ClientError, asyncio.TimeoutError, ValueError) as error:
            LOG.info('Plugin %s: picture not read (%s)', entry.id, error)
            return None
        if not store_image_ok(body):
            LOG.info('Plugin %s: %s is not a PNG the Plugins page takes', entry.id, STORE_IMAGE)
            return None
        try:
            kept.parent.mkdir(parents=True, exist_ok=True)
            for old in kept.parent.glob(f'{entry.id}-*.png'):
                old.unlink(missing_ok=True)
            kept.write_bytes(body)
        except OSError as error:
            LOG.warning('Plugin %s: picture not kept (%s)', entry.id, error)
        return body

    async def readme_image(self, plugin_id, path):
        """(body, media type) of a picture a listed plugin's README names by the relative `path`, or None: from its
        folder, or fetched from GitHub at the plugin's commit from the plugin's own folder and kept under
        data/images/readme (one commit per plugin). Only a path of README_IMAGE_PATH with an extension of
        README_IMAGE_TYPES, and only a picture of that kind (readme_image_type)."""
        entry = self.listed().get(plugin_id)
        if entry is None or not isinstance(path, str) or len(path) > README_IMAGE_PATH_MAX \
                or not README_IMAGE_PATH.fullmatch(path):
            return None
        suffix = Path(path).suffix.lower()
        kind = README_IMAGE_TYPES.get(suffix)
        if kind is None:
            return None
        if entry.folder is not None:
            folder = Path(entry.folder).resolve()
            try:
                file = (folder / path).resolve()
                if not file.is_relative_to(folder):
                    return None
                body = file.read_bytes()
            except OSError:
                return None
            media = readme_image_type(body, kind)
            return (body, media) if media else None
        found = GITHUB_LINK.match(entry.repo or '')
        if not found or not re.fullmatch(r'[0-9a-f]{40}', entry.ref or ''):
            return None
        kept_in = self.data / 'images' / 'readme' / f'{entry.id}-{entry.ref}'
        kept = kept_in / (hashlib.sha256(path.encode()).hexdigest()[:32] + suffix)
        try:
            body = kept.read_bytes()
        except OSError:
            body = None
        if body is not None:
            media = readme_image_type(body, kind)
            return (body, media) if media else None
        base = '' if entry.path in ('', '.') else entry.path.strip('/') + '/'
        url = GITHUB_RAW.format(owner=found.group(1), repo=found.group(2), ref=entry.ref, path=base + path)
        import aiohttp
        try:
            if self.http is None or self.http.closed:
                self.http = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=15),
                                                  headers={'User-Agent': self.fetcher.user_agent})
            async with self.http.get(url) as response:
                if response.status != 200:
                    return None
                body = bytes(await read_whole(response, README_IMAGE_MAX))
        except (aiohttp.ClientError, asyncio.TimeoutError, ValueError) as error:
            LOG.info('Plugin %s: README picture %s not read (%s)', entry.id, path, error)
            return None
        media = readme_image_type(body, kind)
        if media is None:
            LOG.info('Plugin %s: README picture %s is not a picture the README shows', entry.id, path)
            return None
        try:
            kept_in.mkdir(parents=True, exist_ok=True)
            # One commit per plugin: the pictures of an older commit go.
            older = re.compile(re.escape(entry.id) + r'-[0-9a-f]{40}')
            for old in kept_in.parent.iterdir():
                if old != kept_in and older.fullmatch(old.name):
                    for file in old.iterdir():
                        file.unlink(missing_ok=True)
                    old.rmdir()
            kept.write_bytes(body)
        except OSError as error:
            LOG.warning('Plugin %s: README picture %s not kept (%s)', entry.id, path, error)
        return body, media

    def payload(self, language='en'):
        self.settle()
        self.scan_folders()
        listed = self.listed()
        installed = {}
        running = self.running()
        for inbox, records in self.store.everywhere().items():
            installed[inbox] = []
            for record in records:
                entry = self.entry_for(record)
                if entry and entry.id not in listed:
                    listed[entry.id] = entry   # an installed release the index no longer lists
                installed[inbox].append({'id': record['id'], 'version': record.get('version', ''),
                                         'source': record.get('source', 'index'), 'ref': record.get('ref'),
                                         'origin': record_origin(record), 'branch': record.get('branch'),
                                         'auto': bool(record.get('auto')),
                                         'blocked': self.blocked_record(record),
                                         'parts': record.get('parts', []), 'values': record.get('values', {}),
                                         'consent': (record.get('consent') or {}).get('permissions'),
                                         'state': record.get('state', 'active'), 'reason': record.get('reason'),
                                         'log': record.get('log'),
                                         # Why it failed (build_failures.failure_kind), also for a failure kept before
                                         # kinds were: the editor reads the kind alone.
                                         'kind': record.get('kind') or ((record.get('reason') if record.get('reason') in ('interrupted', 'cancelled')
                                                                         else 'build') if record.get('state') == 'failed' else None),
                                         'waited': record.get('waited'),
                                         # The version it ran before its last update, to go back to (go_back).
                                         'before': (record.get('before') or {}).get('version'),
                                         # Whether the screen said after the build that it runs it (_verify).
                                         'verified': record.get('verified'),
                                         # Whether the screen runs it (runs): the editor says so when it does not.
                                         'running': runs(inbox, record, running),
                                         # The version it runs instead, when it was built elsewhere: the editor names it.
                                         'runs_version': runs_version(inbox, record, running),
                                         # The newest of its own source, what an update of it builds (entry_asked):
                                         # the list has one entry of an id, a test's when one screen runs a branch, and a
                                         # screen on the index release was offered that test as an update for good.
                                         'newest': self.newest_for(record),
                                         **({'failed_update': record['failed_update']} if record.get('failed_update') else {}),
                                         # Which of its secrets for this screen alone are set (never their values).
                                         'secrets': {item['id']: self.secrets.has(
                                             record['id'], item['id'], inbox, None if record.get('source') == 'folder'
                                             else record_origin(record))
                                             for item in (entry.manifest['inputs'] if entry else [])
                                             if item['kind'] == 'secret' and item['scope'] == 'screen'}})
        secrets = {}
        for entry in listed.values():
            for item in entry.manifest['inputs']:
                if item['kind'] == 'secret':
                    secrets.setdefault(entry.id, {})[item['id']] = self.secrets.has(
                        entry.id, item['id'], origin=None if entry.source == 'folder' else entry.origin)
        entities = plugin_entities(listed.values(), getattr(self.manager.ha, 'states', {}) or {})
        # What an entity option that says which entities it is for needs of them, and their devices' names (0.26).
        facts, devices = entity_facts(listed.values(), getattr(self.manager.ha, 'states', {}) or {},
                                      getattr(self.manager.ha, 'registry', None), getattr(self.manager.ha, 'devices', None))
        # Per screen: the features its board and its plugins bring, and why a plugin cannot go on it when that is
        # something only the app knows (a feature nothing brings, a plugin it needs that does not fit, ESPHome too old).
        # The editor works out the board, PSRAM and room itself.
        features, fit = {}, {}
        for screen in map(self.known_board, self.screens()):
            features[screen['id']] = sorted(self.features_on(screen))
            reasons = {entry.id: reason for entry in listed.values()
                       if (reason := self.fits(entry, screen)) in ('esphome', 'feature', 'needs', 'built_in')}
            if reasons:
                fit[screen['id']] = reasons
        return {'api': api_text(), 'plugins': [self.editor_plugin(entry, language) for entry in listed.values()],
                'entities': entities, 'entity_facts': facts, 'devices': devices,
                'installed': installed, 'running': running, 'secrets': secrets,
                'features': features, 'fit': fit, 'likes': self.liker.view(),
                'index': {'at': self.index_state['at'], 'error': self.index_state['error']},
                'folders': {'path': str(self.folder_root()), 'errors': self.folder_errors},
                'fetch': self.fetcher.status()}
