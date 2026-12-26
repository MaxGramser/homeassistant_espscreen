"""A yes or no of the app's own, kept in a file of its own under /data: on until the person turns it off in Settings. The
app's and not a browser's, so it holds in every browser and in the Companion app (Layoutbot, GitHub #561; the tiles drawn
ahead, faces_ahead.py)."""
from pathlib import Path

import atomic


class Choice:
    def __init__(self, path):
        self.path = Path(path)
        self.on = (atomic.read_json(self.path, 1) or {}).get('on') is not False

    def set(self, on):
        self.on = bool(on)
        atomic.write_json(self.path, {'version': 1, 'on': self.on})
