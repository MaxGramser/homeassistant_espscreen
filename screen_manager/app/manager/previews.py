"""What only the editor uses: the firmware's pictures of its tiles, the photos and icons it may choose, and the layouts it
has not saved (docs/EMULATOR_ARCHITECTURE.md)."""
from collections import OrderedDict

import button_images
import draw_tools
import face_drawer
import face_store
import faces_ahead
import node_runtime
import preview_images
import screen_icons
from choice import Choice
from editor_files import STATIC


class Previews:
    def boot_previews(self):
        self.icons = screen_icons.ScreenIcons(self, self.path.parent)
        # The buttons' own photos (docs/BUTTON.md, "A picture"), kept in the app's data for good.
        self.button_images = button_images.ButtonImages(self.path.parent)
        # What the editor's firmware drew in one browser, for the next one (face_store.py).
        self.faces = face_store.FaceStore(self.path.parent)
        # And the app drawing them itself, for a browser that cannot (face_drawer.py), with Node fetched when it is first needed.
        self.node = node_runtime.NodeRuntime(self.path.parent)
        # The tools a plugin is drawn with here, fetched at the first drawing (plugins/drawing.py).
        self.draw_tools = draw_tools.DrawTools(self.path.parent)
        self.drawer = face_drawer.FaceDrawer(self.node, STATIC)
        # What the editor shows, drawn while nobody is there (faces_ahead.py).
        self.ahead = faces_ahead.FacesAhead(self.path.parent, self.faces, self.node, STATIC,
                                            busy=lambda: bool(self.listeners) or self.build_queue.busy())
        # Settings -> Layoutbot: whether the editor shows its bot (docs/LAYOUTBOT.md, "Turning it off").
        self.layoutbot = Choice(self.path.parent / 'layoutbot.json')
        # The editor's firmware previews (preview_images): the tiles of each layout one compiled, by its revision (the
        # `rev` its questions carry), the last few kept, and the last one for a question without a known revision.
        self.preview_tiles, self.preview_layouts = [], OrderedDict()
        # The screen a preview's layout is of, by its revision: whose plugins it runs (plugin_home).
        self.preview_screens = {}
        # And its record, whose top bars open their entities' cards (preview_questions.py).
        self.preview_records = {}

    def keep_preview(self, revision, tiles, screen, record):
        """The layout a preview runs, for the questions it asks next; the oldest makes way."""
        self.preview_layouts[revision] = tiles
        self.preview_layouts.move_to_end(revision)
        self.preview_screens[revision], self.preview_records[revision] = screen, record
        while len(self.preview_layouts) > preview_images.LAYOUTS:
            gone, _ = self.preview_layouts.popitem(last=False)
            self.preview_screens.pop(gone, None)
            self.preview_records.pop(gone, None)
            self.shelves.pop(preview_images.inbox_of(gone), None)
