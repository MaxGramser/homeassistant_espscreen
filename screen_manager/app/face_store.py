"""The editor's pictures, kept for every browser (docs/EMULATOR_ARCHITECTURE.md, "Kept in the app").

The editor shows only what the firmware draws, and the firmware runs in the browser: the app's host may be a Raspberry
Pi, which draws nothing. A browser keeps what it drew (web/src/model/face-cache.ts), so a second visit shows the library
and the overview at once. But only that browser: a phone opened for the first time drew everything again, and drawing
is what a phone is slowest at. So a browser hands what it drew to the app, and the next browser asks the app before it
draws. The app keeps and gives; it never draws and never reads a picture.

A picture is kept by its key, the text the editor made for it (web/src/stores/faces.ts faceKey: the glass, the firmware
that drew it, the tile and its options; or an overview picture's key). Another firmware, look, language or option is
another key, so nothing here is ever out of date: a picture nobody asks for any more goes after KEEP_DAYS, and the
oldest go when the room is full.

Never a picture a camera made (PRIVATE): the card of a camera or an image entity, and any other card whose key names
one (a plugin's tile of a camera, a tile with one in its options). What a camera saw stays in the browser that showed
it, out of the app's data. The editor does not send one and keep() takes none.

Kept under the app's data as `faces/<name of the glass>/<name of the key>`: one line of JSON (the key, its sizes and
parts) and the PNG after it. Not in a backup of Home Assistant (config.yaml, backup_exclude): a browser draws them again. name() is a hash both sides work out the same way (web/src/model/shared-faces.ts
faceName), so the editor knows from the list of names what to ask for without sending a key.
"""
import base64
import json
import os
import re
import threading
import time
from pathlib import Path

import atomic

MOST_BYTES = 64 << 20         # everything kept, in bytes
MOST_FACE = 1 << 20           # one picture: an overview of the largest glass is a few hundred KB
MOST_REQUEST = 3 << 20        # one upload of several pictures
MOST_KEY = 4096
MOST_KEYS = 80                # the keys of one question
KEEP_DAYS = 30
PNG = b'\x89PNG\r\n\x1a\n'
# The entities whose picture is one of somebody's home, wherever a key names one: as the tile's own entity, as a
# plugin tile's, or in an option.
PRIVATE = re.compile(r'"(?:camera|image)\.[a-z0-9_]')
# A page of a draft (faces.ts PAGE): it is that browser's draft, not a picture of a tile.
PAGE = 'page'


def name(text):
    """Sixteen hex digits for a text: two rounds of FNV-1a over its UTF-8 bytes, as faceName() in the editor does. A
    name finds a file; the key inside it says whether it is the one."""
    data = text.encode('utf-8')
    first, second = 0x811C9DC5, 0x9747B28C
    for byte in data:
        first = ((first ^ byte) * 0x01000193) & 0xFFFFFFFF
        second = ((second ^ byte) * 0x01000193) & 0xFFFFFFFF
        second = ((second << 5) | (second >> 27)) & 0xFFFFFFFF
    return f'{first:08x}{second:08x}'


def shareable(key):
    """Whether the picture of this key may be kept here: a key the editor makes, of no camera and no draft's page."""
    if not isinstance(key, str) or not 0 < len(key) <= MOST_KEY:
        return False
    try:
        parts = json.loads(key)
    except ValueError:
        return False
    if not isinstance(parts, list) or len(parts) < 3 or not isinstance(parts[0], str):
        return False
    return parts[1] != PAGE and not PRIVATE.search(key)


def _png_size(data):
    """The width and height a PNG says it has, or None for anything that is not a PNG of a sensible size."""
    if len(data) < 33 or data[:8] != PNG or data[12:16] != b'IHDR':
        return None
    width, height = int.from_bytes(data[16:20], 'big'), int.from_bytes(data[20:24], 'big')
    return (width, height) if 0 < width <= 4096 and 0 < height <= 4096 else None


class FaceStore:
    def __init__(self, data, most=MOST_BYTES, now=time.time):
        self.root = Path(data) / 'faces'
        self.most, self.now = most, now
        self._sizes = None   # {path: (bytes, last used)}, read once from the folder
        # Every request is a thread of its own (server.py faces_look, faces_keep), and two browsers ask at once.
        self._lock = threading.RLock()

    # ----- what is kept -----
    def _all(self):
        if self._sizes is None:
            self._sizes = {}
            if self.root.is_dir():
                for folder in os.scandir(self.root):
                    if not folder.is_dir():
                        continue
                    for entry in os.scandir(folder.path):
                        if entry.is_file():
                            stat = entry.stat()
                            self._sizes[entry.path] = (stat.st_size, stat.st_mtime)
        return self._sizes

    def _path(self, glass, key):
        return self.root / name(glass) / name(key)

    def names(self, glass):
        """The names of what is kept for a glass: the editor asks only for those."""
        folder = str(self.root / name(glass)) + os.sep
        with self._lock:
            paths = list(self._all())
        return sorted(Path(path).name for path in paths if path.startswith(folder))

    def size(self):
        """Everything kept, in bytes."""
        with self._lock:
            return sum(size for size, _ in self._all().values())

    def forget_others(self, mark):
        """The pictures another build of the firmware drew go: the editor of this app names its own in every key it asks
        for (web/src/model/faces.ts `by`), so nobody asks for those any more."""
        with self._lock:
            paths = list(self._all())
        gone = 0
        for path in paths:
            try:
                with open(path, 'rb') as handle:
                    by = json.loads(json.loads(handle.readline())['key'])[1]
            except (OSError, ValueError, KeyError, IndexError, TypeError):
                continue
            if isinstance(by, str) and by.startswith('firmware:') and by != f'firmware:{mark}':
                with self._lock:
                    self._drop(path)
                gone += 1
        return gone

    def look(self, glass, keys):
        """The pictures kept of these keys, each as the editor handed it in. A picture that is given counts as used."""
        found = []
        for key in keys[:MOST_KEYS]:
            if not shareable(key):
                continue
            path = self._path(glass, key)
            try:
                raw = path.read_bytes()
            except OSError:
                continue
            head, _, png = raw.partition(b'\n')
            try:
                face = json.loads(head)
            except ValueError:
                continue
            if face.get('key') != key or _png_size(png) is None:
                continue
            found.append({**face, 'png': base64.b64encode(png).decode('ascii')})
            with self._lock:
                self._used(path)
        return found

    def _used(self, path):
        """Its last use, written at most once a day: a picture that is looked at stays."""
        size, at = self._all().get(str(path), (0, 0))
        now = self.now()
        if now - at > 86400:
            try:
                os.utime(path, (now, now))
            except OSError:
                return
            self._all()[str(path)] = (size, now)

    # ----- keeping -----
    def keep(self, glass, faces):
        """Keep the pictures a browser drew; how many were taken. What is not a picture of a key that may be kept is
        left out without a word: the editor loses nothing by it."""
        if not isinstance(glass, str) or not 0 < len(glass) <= 512 or not isinstance(faces, list):
            raise ValueError('faces')
        taken = 0
        for face in faces:
            if not isinstance(face, dict):
                continue
            key = face.get('key')
            if not shareable(key):
                continue
            try:
                png = base64.b64decode(face.get('png') or '', validate=True)
            except (ValueError, TypeError):
                continue
            size = _png_size(png)
            if size is None or len(png) > MOST_FACE:
                continue
            numbers = {field: face.get(field) for field in ('width', 'height', 'columns', 'rows')}
            if any(type(value) is not int or not 0 <= value <= 4096 for value in numbers.values()):
                continue
            head = {'key': key, **numbers}
            parts, blocks = face.get('parts'), face.get('blocks')
            if isinstance(parts, dict) and len(json.dumps(parts)) <= 8192:
                head['parts'] = parts
            if isinstance(blocks, str) and len(blocks) <= 4096:
                head['blocks'] = blocks
            path = self._path(glass, key)
            data = json.dumps(head, separators=(',', ':')).encode('utf-8') + b'\n' + png
            with self._lock:
                try:
                    atomic.write_bytes(path, data, durable=False)
                except OSError:
                    continue
                self._all()[str(path)] = (len(data), self.now())
            taken += 1
        if taken:
            with self._lock:
                self._make_room()
        return taken

    def _make_room(self):
        """What nobody asked for in KEEP_DAYS goes, and the pictures used longest ago until the rest fits."""
        kept, now = self._all(), self.now()
        for path, (_, at) in list(kept.items()):
            if now - at > KEEP_DAYS * 86400:
                self._drop(path)
        total = sum(size for size, _ in kept.values())
        if total <= self.most:
            return
        for path, (size, _) in sorted(kept.items(), key=lambda item: item[1][1]):
            self._drop(path)
            total -= size
            if total <= self.most * 9 // 10:
                break

    def _drop(self, path):
        try:
            os.unlink(path)
        except OSError:
            pass
        self._all().pop(path, None)
