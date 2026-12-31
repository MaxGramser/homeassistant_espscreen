"""The prebuilt firmware GitHub makes of the recommended boards (docs/PREBUILT.md): which there is for a board, fetching
it, and giving it a screen's passport, so New screen's quick start puts a screen on without compiling anything.

.github/workflows/prebuilt.yml builds it on every release and on dev, and publishes it on the release `prebuilt`: one
manifest per ref (`dev.json`, `screens-v0.5.0.json`, tools/prebuilt.py manifest) and one packed flash image per board. An
app takes only what was built from the ref its own screens build from (core.ref), so a prebuilt screen is what a build
would have made. The image is the same for everyone; everything that is one screen's own is in its passport, which is
filled in here, on the person's own machine. tests/test_prebuilt.py.
"""
import asyncio
import gzip
import hashlib
import io
import json
import logging
import os
import re
import time

import aiohttp

import passport
import prebuilt_variants
from core import REPO, SHAPES, channel, ref

LOG = logging.getLogger('screen_manager')

# ESP_SCREENS_PREBUILT points elsewhere (a local test), or turns it off ('off').
RELEASE = f'{REPO}/releases/download/prebuilt'
FORMAT = 1
# How long an answer about the manifest stands, and how long one that says "still building" does.
KEEP, KEEP_BUILDING = 600, 30
LIST_SECONDS, IMAGE_SECONDS = 10, 300
MOST = 32 * 1024 * 1024   # no board has a larger flash; a packed file that unpacks to more is refused
FILE = re.compile(r'[A-Za-z0-9._-]{1,120}\.bin\.gz')


class Unavailable(Exception):
    """There is no prebuilt firmware to install now; the message is for the build's log."""


class Prebuilt:
    def __init__(self, source=None):
        self.source = source or os.environ.get('ESP_SCREENS_PREBUILT', RELEASE)
        self.kept = None    # (until, ref, manifest or None)
        self.asking = asyncio.Lock()

    def on(self):
        """Only an app with a channel knows which firmware is its own: a local copy or a fork builds its screens."""
        return self.source != 'off' and (channel() is not None or self.source != RELEASE)

    async def manifest(self):
        """The manifest of this app's ref, or None when there is none or GitHub does not answer."""
        if not self.on():
            return None
        async with self.asking:
            wanted = ref()
            if self.kept and self.kept[0] > time.monotonic() and self.kept[1] == wanted:
                return self.kept[2]
            found = None
            try:
                async with aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=LIST_SECONDS)) as http:
                    async with http.get(f'{self.source}/{wanted}.json') as response:
                        if response.status == 200:
                            found = await response.json(content_type=None)
            except (aiohttp.ClientError, TimeoutError, ValueError) as error:
                LOG.info('No answer about prebuilt firmware: %s', type(error).__name__)
            if not isinstance(found, dict) or found.get('format') != FORMAT or found.get('ref') != wanted:
                found = None
            settled = found and all(entry.get('state') != 'building' for entry in found['boards'].values())
            self.kept = (time.monotonic() + (KEEP if settled else KEEP_BUILDING), wanted, found)
            return found

    async def of(self, board, language='en', picked=None, revision=None, edition=None):
        """What New screen says of a board: {state, size, plugins}. `state`: 'ready'; 'building' (GitHub is at it and
        there is none yet); 'missing'; or why this screen needs a build of its own: 'language', 'revision' (another silicon
        of the chip); 'off' for a board, or in an app, that has none at all. `picked`: the parts chosen for the board;
        `edition`: another edition than the standard one (prebuilt_variants.editions)."""
        if not self.on() or board not in prebuilt_variants.boards(SHAPES):
            return {'state': 'off'}
        try:
            wanted = prebuilt_variants.key(board, SHAPES[board], picked, edition)
        except (KeyError, TypeError):   # an edition this board does not have, or no name at all
            return {'state': 'missing'}
        found = ((await self.manifest() or {}).get('boards') or {}).get(wanted)
        if not found:
            return {'state': 'missing'}
        if not found.get('file'):
            return {'state': 'building' if found.get('state') == 'building' else 'missing'}
        lowest, highest = found.get('revisions') or (0, 0xFFFF)
        spoken = found.get('languages') or []
        state = 'language' if language not in spoken and language.split('-')[0] not in spoken else \
            'revision' if revision is not None and not lowest <= revision <= highest else 'ready'
        return {'state': state, 'size': found.get('packed'), 'firmware': found.get('firmware'),
                'plugins': found.get('plugins') or []}

    async def image(self, variant, folder):
        """The whole flash image of one firmware (prebuilt_variants.key), checked against the manifest; Unavailable when it cannot be had. The packed
        file is kept in `folder`, so a second screen of the same board takes no download."""
        entry = ((await self.manifest() or {}).get('boards') or {}).get(variant) or {}
        name = entry.get('file') or ''
        if not FILE.fullmatch(name):
            raise Unavailable('GitHub has no prebuilt firmware for this board right now.')
        path = folder / name
        if path.is_file():
            data = await asyncio.to_thread(self.unpack, path.read_bytes(), entry)
            if data:
                return data
        try:
            async with aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=IMAGE_SECONDS)) as http:
                async with http.get(f'{self.source}/{name}') as response:
                    if response.status != 200:
                        raise Unavailable(f'GitHub did not give the prebuilt firmware ({response.status}).')
                    packed = await response.content.read(MOST)
                    while chunk := await response.content.read(MOST):
                        packed += chunk
                        if len(packed) > MOST:
                            raise Unavailable('The prebuilt firmware is larger than any board.')
        except (aiohttp.ClientError, TimeoutError) as error:
            self.kept = None
            raise Unavailable(f'The prebuilt firmware could not be downloaded ({type(error).__name__}).') from None
        data = await asyncio.to_thread(self.unpack, packed, entry)
        if not data:
            self.kept = None    # the manifest may have moved on under us: ask again next time
            raise Unavailable('The prebuilt firmware does not match its checksum; nothing was installed.')
        folder.mkdir(parents=True, exist_ok=True)
        for old in folder.glob('*.bin.gz'):
            if old.name.endswith(f'-{variant}.bin.gz'):
                old.unlink(missing_ok=True)
        path.write_bytes(packed)
        return data

    @staticmethod
    def unpack(packed, entry):
        """The image in a packed file, or None when it is not the one the manifest names."""
        try:
            with gzip.GzipFile(fileobj=io.BytesIO(packed)) as file:
                data = file.read(MOST + 1)
        except (OSError, EOFError, ValueError):
            return None
        return data if len(data) <= MOST and hashlib.sha256(data).hexdigest() == entry.get('sha256') else None


def passport_of(profile, wifi, landscape):
    """A screen's passport from its own YAML (`profile`, read) and the network it names (`wifi`: ssid, password), so a
    prebuilt screen and a build of that YAML are the same screen. `landscape`: the board's own rotation."""
    own, ota = profile['substitutions'], profile['ota']
    access = profile['wifi']['ap']
    return passport.block(
        name=own['DEVICE_NAME'], friendly_name=own['DEVICE_FRIENDLY_NAME'], language=own.get('LANGUAGE') or 'en',
        wifi_ssid=wifi['ssid'], wifi_password=wifi['password'], api_key=profile['api']['encryption']['key'],
        ota_password=next(item['password'] for item in ota if item.get('platform') == 'esphome'),
        hotspot_ssid=access['ssid'], hotspot_password=access['password'],
        upright=str(own.get('LVGL_ROTATION', landscape)) != str(landscape))
