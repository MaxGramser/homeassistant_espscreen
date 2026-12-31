"""A copy of a screen's layout from before every change an AI made (docs/MCP.md, "Undo"), so a change can be taken back,
and the taking back as well. The last KEEP of each screen, in one file of the app's own.

The copy is on disk before the change is saved: `keep` raises when it cannot be, and then nothing is changed."""
from copy import deepcopy
import time

import atomic
from page_layout import fingerprint, new_id

KEEP = 20


class History:
    def __init__(self, path, clock=time.time):
        self.path, self.clock = path, clock
        try:
            data = atomic.read_json(path, 1)
        except RecursionError:   # nested past reading: as good as no file
            data = None
        screens = data.get('screens') if data else None
        self.screens = {str(inbox): [entry for entry in entries if self.whole(entry)][-KEEP:]
                        for inbox, entries in (screens if isinstance(screens, dict) else {}).items() if isinstance(entries, list)}

    @staticmethod
    def whole(entry):
        return isinstance(entry, dict) and isinstance(entry.get('id'), str) and isinstance(entry.get('layout'), dict) \
            and isinstance(entry.get('grid'), dict) and isinstance(entry.get('what'), str)

    def of(self, inbox):
        """The copies of a screen, the newest first."""
        return deepcopy(self.screens.get(inbox, [])[::-1])

    def keep(self, inbox, layout, grid, what, undoes=()):
        """Keep `layout` as it is now, before `what` is done to it; the copy's id. `undoes`: the changes this one takes back."""
        entry = {'id': new_id(), 'at': int(self.clock()), 'what': what, 'grid': dict(grid), 'layout': deepcopy(layout), 'after': '',
                 **({'undoes': list(undoes)} if undoes else {})}
        self._write({**self.screens, inbox: [*self.screens.get(inbox, []), entry][-KEEP:]})
        return entry['id']

    def done(self, inbox, change, layout):
        """The change went through and this is the layout it made: whether someone changed it since shows by this mark."""
        self._write({**self.screens, inbox: [{**entry, 'after': fingerprint(layout)} if entry['id'] == change else entry
                                             for entry in self.screens.get(inbox, [])]})

    def drop(self, inbox, change):
        """The change was refused after all: its copy says nothing."""
        self._write({**self.screens, inbox: [entry for entry in self.screens.get(inbox, []) if entry['id'] != change]})

    def undone(self, inbox):
        """The ids of the changes that are taken back now: those a taking back names, unless that was taken back itself."""
        gone = set()
        for entry in reversed(self.screens.get(inbox, [])):
            if entry['id'] not in gone:
                gone.update(entry.get('undoes') or ())
        return gone

    def _write(self, screens):
        atomic.write_json(self.path, {'version': 1, 'screens': screens})
        self.screens = screens
