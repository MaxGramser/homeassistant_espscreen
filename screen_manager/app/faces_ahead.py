"""The editor's tiles drawn ahead, while nobody is there (docs/EMULATOR_ARCHITECTURE.md, "Drawn ahead").

The editor shows a home's whole library as the screens' firmware draws it, and the pages of its screens. A browser keeps
what it drew and hands it to the app for the next one (face_store.py), but after every update of the app the firmware is
another one and all of it has to be drawn anew, by whoever opens the editor first, while they look at it. This machine is on
all night. So the app draws it when nobody does anything: the same firmware, run here (face_drawer.py).

Nothing here knows what a library holds or how a tile is laid out. The editor knows, and tells it: while it stands open
and nobody touches it, it hands in the very layouts it would have its firmware draw, each tile with the key its picture is
kept under (web/src/composables/useLibraryAhead.ts). Those stay here, per glass, and are what is drawn: once for what is not
kept yet, and again under the new firmware's name after an update.

It is never in the way. It begins only when nobody asked the app anything for QUIET and no screen is being built, takes one
small piece at a time and rests twice as long as that took, and stops at the next piece when somebody opens the editor. It
leaves a machine that is short of memory alone. Settings, Drawing the tiles turns it off.

What it does not know: who asks the app something (server.py says so, `touch`), and how a layout becomes a picture (`draw`,
which routes/preview.py hands it). tests/test_faces_ahead.py.
"""
import asyncio
import json
import logging
import os
from pathlib import Path
import time

import atomic
import build_memory
from choice import Choice
import face_drawer
import face_store

LOG = logging.getLogger('screen_manager')

VERSION = 1
# Nobody asked for anything this long; how often that is looked at; and how long it rests after a piece, as many times as
# the piece took, half a second at the least.
QUIET, EVERY, REST, LEAST = 20 * 60, 5 * 60, 2, 0.5
# Home Assistant is worth more than a picture nobody looks at yet: more memory than a question of somebody's needs.
ROOM_MB = 800
# What it draws leaves room in the app's keeping for what browsers hand in.
SHARE = 0.8
# A tile that gave no picture (a camera that is away, one no layout takes) is tried again the next day, and so is a download
# of Node that did not come in.
AGAIN = 24 * 3600
# What one editor may hand in, and for how many glasses that is kept.
MOST_REQUEST, MOST_BATCHES, MOST_FACES, MOST_GLASSES = 3 << 20, 400, 8000, 40


def without(layout, slots, columns, rows):
    """The layout without the tiles at these slots, as page_layout.refused_tiles counts them."""
    def stays(page, tile):
        place = tile.get('placement') or {}
        return page * columns * rows + place.get('row', 0) * columns + place.get('column', 0) not in slots
    return {**layout, 'pages': [{**page, 'tiles': [tile for tile in page['tiles'] if stays(at, tile)]} for at, page in enumerate(layout['pages'])]}


class FacesAhead:
    def __init__(self, data, faces, node, static, busy=lambda: False, free=build_memory.available_mb, clock=time.monotonic, now=time.time):
        self.folder = Path(data) / 'ahead'
        self.choice = Choice(Path(data) / 'faces-ahead.json')
        self.faces, self.node, self.static = faces, node, Path(static)
        self.busy, self.free, self.clock, self.now = busy, free, clock, now
        self.draw = None       # async (question) -> the cards of its pages, cut out: routes/preview.py hands it in
        self.versions = None   # async (screen, abi) -> {plugin: version} of what a screen runs
        self.touched, self.working = clock(), False
        self.tried, self.fetched, self._build = {}, 0, None

    # ---- What the editor hands in ----
    def _path(self, glass):
        return self.folder / f'{face_store.name(glass)}.json'

    def take(self, data):
        """The layouts of one glass: {glass, question, batches: [{layout, examples, faces: [[slot, key]], library?}],
        library}. `question` is what every layout of it is asked with (api/firmware-preview/draw). It takes the place of what
        was handed in before. Without `library` it is a phone's, which lists its library and shows none of its tiles: what
        another browser handed in of that (the batches with `library`) stays."""
        glass, question, batches = data.get('glass'), data.get('question'), data.get('batches')
        if not isinstance(glass, str) or not 0 < len(glass) <= 512 or not isinstance(question, dict) or not isinstance(batches, list) or len(batches) > MOST_BATCHES:
            raise ValueError('ahead')
        face_drawer.glass_of(question.get('glass'))
        if data.get('library') is not True:
            before = atomic.read_json(self._path(glass), VERSION) or {}
            batches = [*batches, *(batch for batch in before.get('batches', []) if batch.get('library'))]
        kept, count = [], 0
        for batch in batches:
            if not isinstance(batch, dict):
                raise ValueError('ahead')
            layout, faces, examples = batch.get('layout'), batch.get('faces'), batch.get('examples')
            if not isinstance(layout, dict) or not isinstance(layout.get('pages'), list) or not isinstance(faces, list):
                raise ValueError('ahead')
            # Never a camera's picture, nor one of another glass.
            own = [[slot, key] for slot, key in faces if type(slot) is int and face_store.shareable(key) and json.loads(key)[0] == glass]
            count += len(own)
            if own:
                kept.append({'layout': layout, 'faces': own, 'examples': [slot for slot in examples if type(slot) is int] if isinstance(examples, list) else [],
                             **({'library': True} if batch.get('library') is True else {})})
        if count > MOST_FACES:
            raise ValueError('ahead')
        question = {key: question[key] for key in ('shape', 'glass', 'language', 'settings', 'offset', 'plugins', 'bar_examples') if key in question}
        atomic.write_json(self._path(glass), {'version': VERSION, 'glass': glass, 'question': question, 'batches': kept}, separators=(',', ':'))
        os.utime(self._path(glass), (self.now(), self.now()))
        for path in self._offers()[MOST_GLASSES:]:
            path.unlink(missing_ok=True)
        return count

    def asked(self, glass):
        """A browser asked for the pictures of this glass: what was handed in for it stays worth drawing."""
        path = self._path(glass)
        try:
            if self.now() - path.stat().st_mtime > 24 * 3600:
                os.utime(path, (self.now(), self.now()))
        except OSError:
            pass

    def _offers(self):
        """What was handed in, the glass that was looked at last first; one nobody looked at for as long as a picture is
        kept goes."""
        found = []
        for path in self.folder.glob('*.json') if self.folder.is_dir() else []:
            try:
                at = path.stat().st_mtime
            except OSError:
                continue
            if self.now() - at > face_store.KEEP_DAYS * 86400:
                path.unlink(missing_ok=True)
            else:
                found.append((at, path))
        return [path for _, path in sorted(found, reverse=True)]

    # ---- What is still to be drawn ----
    def build(self):
        """The name the editor gives this app's firmware in a key, and the number its plugins' modules carry."""
        if self._build is None:
            files = json.loads((self.static / 'drawer.json').read_text())
            self._build = Path(files['firmware']['full']['binary']).name, files.get('plugin_abi') or ''
        return self._build

    def key_now(self, key, versions):
        """The key of the same tile under the firmware this app has now, or None for a plugin's tile that is not drawn
        here any more. A key is a text: one that needs no change stays the one that was handed in."""
        parts = json.loads(key)
        mark, abi = self.build()
        by = parts[1]
        if by.startswith('firmware:'):
            now = f'firmware:{mark}'
        else:
            plugin = by.partition('@')[0]
            if plugin not in versions:
                return None
            now = f'{plugin}@{versions[plugin]}#{abi}'
        return key if by == now else json.dumps([parts[0], now, *parts[2:]], ensure_ascii=False, separators=(',', ':'))

    async def _open(self, path):
        """What was handed in for one glass, its keys as they are now: (offer, [(batch, {slot: key} still to draw)]), and
        how many there are in all."""
        offer = await asyncio.to_thread(atomic.read_json, path, VERSION)
        if not offer:
            return None, [], 0
        runs = offer['question'].get('plugins') or {}
        versions = await self.versions(str(runs.get('screen') or ''), self.build()[1]) if self.versions and runs.get('ids') else {}

        def sift():
            have, left, total, since = set(self.faces.names(offer['glass'])), [], 0, self.now() - AGAIN
            for batch in offer['batches']:
                keys = {slot: self.key_now(key, versions) for slot, key in batch['faces']}
                keys = {slot: key for slot, key in keys.items() if key}
                total += len(keys)
                missing = {slot: key for slot, key in keys.items() if face_store.name(key) not in have}
                if missing:
                    left.append((batch, missing, {slot for slot, key in missing.items() if self.tried.get(key, 0) < since}))
            return left, total
        left, total = await asyncio.to_thread(sift)
        return offer, left, total

    async def view(self):
        """For Settings: whether it is on, and how many of the tiles that were handed in stand ready."""
        total = ready = 0
        for path in self._offers():
            _, left, count = await self._open(path)
            total += count
            ready += count - sum(len(missing) for _, missing, _ in left)
        return {'on': self.choice.on, 'total': total, 'ready': ready}

    # ---- Drawing, when nobody is there ----
    def touch(self):
        """Somebody asked the app something."""
        self.touched = self.clock()

    def quiet(self):
        return self.choice.on and self.clock() - self.touched >= QUIET and not self.busy()

    def _room(self):
        free = self.free()
        return (free is None or free >= ROOM_MB) and self.faces.size() < self.faces.most * SHARE

    async def loop(self):
        while True:
            await asyncio.sleep(EVERY)
            try:
                await self.round()
            except Exception as error:  # a night without pictures is no reason to stop the app
                LOG.warning('Drawing ahead stopped (%s: %s)', type(error).__name__, error)

    async def round(self):
        """Everything that is still to be drawn, for as long as nobody comes; how many pictures were made."""
        drawn = 0
        if self.draw is None or not self.quiet():
            return drawn
        try:
            for path in self._offers():
                offer, left, _ = await self._open(path)
                for batch, missing, fresh in left:
                    if not fresh:
                        continue
                    if not self.quiet() or not self._room():
                        return drawn
                    if self.node.path() is None:
                        if self.now() - self.fetched > AGAIN:
                            self.fetched = self.now()
                            self.node.want()  # the next look finds it there
                        return drawn
                    if not self.working:
                        self.working = True
                        # What an earlier firmware drew is asked for by nobody any more, and takes the room of what comes.
                        await asyncio.to_thread(self.faces.forget_others, self.build()[0])
                    began = self.clock()
                    for key in missing.values():
                        self.tried[key] = self.now()
                    drawn += await self._piece(offer, batch, missing)
                    await asyncio.sleep(max(LEAST, REST * (self.clock() - began)))
        except face_drawer.Unable as error:
            LOG.info('Nothing is drawn ahead now: %s', error)
        finally:
            self.working = False
            if drawn:
                LOG.info('Drawn ahead for the editor: %d tiles', drawn)
        return drawn

    async def _piece(self, offer, batch, missing):
        question = {**offer['question'], 'layout': batch['layout'], 'examples': batch['examples'], 'cards': True, 'patient': True}
        answer = await self.draw(question)
        if 'refused' in answer:  # a tile the rules of this app take no more: the rest without it
            shape = question['shape']
            question['layout'] = without(batch['layout'], {int(slot) for slot in answer['refused']}, shape['columns'], shape['rows'])
            answer = await self.draw(question)
            if 'refused' in answer:
                return 0
        cards = {card['slot']: card for page in answer['pages'] for card in page['cards'] if card.get('png') and not card.get('wait')}
        faces = []
        for slot, key in missing.items():
            card = cards.get(slot)
            if card:
                _, _, _, columns, rows, *_ = json.loads(key)
                faces.append({'key': key, 'width': card['w'], 'height': card['h'], 'columns': columns, 'rows': rows, 'parts': card.get('parts') or {}, 'png': card['png']})
        return await asyncio.to_thread(self.faces.keep, offer['glass'], faces) if faces else 0
