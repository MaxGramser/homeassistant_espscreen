"""The settings a new screen starts with, where Tessera wants another start on its glass than the firmware's own.

The firmware starts every glass the same (core/settings.py SETTING_RULES), and a screen someone already uses must never
find a setting changed by an update. So a start of its own belongs to the moment a screen is made: New screen keeps what
START says for the board here, by the screen's ESPHome name, and once Home Assistant has the screen it is set there once
and forgotten. From then on the setting is the person's. Another start is one line in START. tests/test_screen_starts.py."""
import logging

import atomic
import core

LOG = logging.getLogger(__name__)

# (from how many inches, the settings). A large glass has room for the Dock under its tiles, and hangs where people who did
# not set it up use it too, so the way to its pages stands there in words (Max, 2027-01-01).
START = (
    (7, {'dock_standing': True}),
)


def start_of(board):
    """{setting: value} a new screen of this board starts with beyond the firmware's own start."""
    shape = core.SHAPES.get(board) or {}
    inch = (shape.get('catalog') or {}).get('inch') or 0
    able = {'dock_standing': bool((shape.get('spacing') or {}).get('dock'))}   # a paper glass has no Dock that stands
    return {key: value for least, settings in START if inch >= least for key, value in settings.items() if able.get(key, True)}


class ScreenStarts:
    def __init__(self, path):
        self.path = path
        data = atomic.read_json(path, 1)
        kept = data.get('boards') if data else None
        self.boards = {str(node): board for node, board in kept.items() if isinstance(board, str)} if isinstance(kept, dict) else {}

    def ask(self, node, board):
        """New screen makes a screen called `node` on this board."""
        if start_of(board):
            self.boards[node] = board
            self._save()
        else:
            self.forget(node)

    def forget(self, node):
        if self.boards.pop(node, None) is not None:
            self._save()

    async def settle(self, screens, nodes, view, change):
        """One look: the screens that are there now get their start. `screens` {node: screen}, `nodes` the ESPHome names that
        still have a profile, `view(screen)` a screen's settings as the editor shows them, `change(inbox, settings)` sets
        them. Home Assistant adds a new device's entities one after another, so while one of these is not there or has
        no state yet, and while the screen is away, the start stays for the next look."""
        for node, board in list(self.boards.items()):
            screen = screens.get(node)
            if not screen:
                if node not in nodes:
                    self.forget(node)   # its profile was removed before the screen ever came
                continue
            wanted, shown = start_of(board), view(screen)
            if not screen.get('online') or shown['owner'] != 'screen' or not set(wanted) <= set(shown['keys']) - set(shown['unavailable']):
                continue
            if wanted:
                await change(screen['id'], wanted)
                LOG.info('%s starts with %s', node, ', '.join(sorted(wanted)))
            if self.boards.get(node) == board:   # not one made again meanwhile
                self.forget(node)

    def _save(self):
        try:
            atomic.write_json(self.path, {'version': 1, 'boards': self.boards})
        except OSError as error:
            LOG.warning('Could not keep the start of new screens (%s)', type(error).__name__)
