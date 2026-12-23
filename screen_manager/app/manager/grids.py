"""The grid of each screen: what its board can hold, the one the owner chose, and which way its glass hangs
(docs/RESPONSIVE.md)."""
import page_delivery
import screen_hang
from core import (board_of, FIRMWARE_MAX_BAR_ITEMS, FIRMWARE_MAX_PAGES, FIRMWARE_MAX_TILES, Grid, grid_of, orientation_at,
    ROTATION_MIN_FIRMWARE, shape_of, SHAPES, turns_of)
from page_layout import FORMAT as PAGE_FORMAT


class Grids:
    def boot_grids(self):
        # Which way each screen is to hang, as the editor chose beside the mockup (app 0.4.85, firmware 0.53.0+).
        self.hangs = screen_hang.ScreenHang(self.path.parent / 'screen-hang.json')

    def verified_grid(self, inbox):
        """Resolve the reported grid, then the installed profile or known board.

        Before fc953e8 (firmware 0.2.77), screens had no shape sensor and
        both shipped boards used 2x3. The first different grid, Waveshare
        4.3 in be66856, shipped after that sensor. An otherwise unidentified
        legacy screen therefore uses 2x3 once it appears in HA's registry.
        An absent screen still waits for discovery rather than being guessed.
        """
        screen = self._discovered(inbox)
        if screen is None:
            return None
        reported = self.reported_grid(inbox)
        if reported is not None:
            return reported
        profile = self.built_as(screen)
        if profile.get('package') and board_of({**screen, 'package': profile['package']}) in SHAPES:
            return self.grid_of(screen)
        if board_of(screen) in SHAPES:
            return self.grid_of(screen)
        return Grid(2, 3).with_ceilings(*self.ceilings(inbox))

    def screen_grids(self, inbox):
        """The grids a screen takes and keeps, each way its glass hangs (firmware 0.53.0+): what its hello said, or the last
        it said while it is offline (page_capabilities); None for a screen whose grid is the one it was built with."""
        sender = self.page_senders.get(inbox) if inbox else None
        return (getattr(sender, 'grids', None) or getattr(sender, 'last_grids', None)) if sender else None

    def turnable(self, inbox):
        """Whether ESP Screens may stand this screen up or lay it down (firmware 0.53.0+): it says the grids it takes,
        and its glass is not square (a square screen turns with its own Rotation setting and keeps its grid)."""
        if not self.screen_grids(inbox):
            return False
        # The glass of its board, which is known offline too (and during the start a turn makes); the shape it reported
        # for a board this app does not know.
        screen = self._discovered(inbox) or {}
        glass = SHAPES.get(board_of(screen)) or screen.get('shape') or {}
        return isinstance(glass.get('width'), int) and glass.get('width') != glass.get('height')

    def wanted_way(self, inbox):
        """The way a screen that takes grids is to hang, 'landscape' or 'portrait': the one the editor chose for it
        (screen_hang), else the way it hangs now. None for a screen that takes no other grid."""
        grids = self.screen_grids(inbox)
        if not grids:
            return None
        screen = self._discovered(inbox) or {}
        device = screen.get('device_id')
        # The profile is read only for a screen someone turned: it says whether the choice still counts (screen_hang).
        chosen = (self.hangs.get(device, self.built_as(screen).get('rotation'))
                  if self.hangs.has(device) and self.turnable(inbox) else None)
        return chosen or ('portrait' if grids['upright'] else 'landscape')

    def takes_grid(self, inbox, columns, rows, way=None):
        """Columns x rows as a Grid with this screen's ceilings when `way` of its glass (the way it is to hang when
        none is named, wanted_way) takes them, else None."""
        grids = self.screen_grids(inbox)
        if not grids or type(columns) is not int or type(rows) is not int:
            return None
        way = way or self.wanted_way(inbox)
        if not page_delivery.grid_takes(grids, way, columns, rows):
            return None
        return Grid(columns, rows, *self.ceilings(inbox))

    def chosen_grid(self, inbox, data):
        """The grid a save chooses for a screen that takes another (firmware 0.53.0+): its adaptation's target when the
        way the screen's glass hangs takes it, else None (the save is counted on the grid the screen is given)."""
        adaptation = data.get('adaptation') if isinstance(data, dict) else None
        target = adaptation.get('to') if isinstance(adaptation, dict) else None
        if not isinstance(target, dict):
            return None
        # Standing up or lying down as well (app 0.4.85): the grid of that way, on glass that turns.
        upright = adaptation.get('upright')
        if upright is not None and (type(upright) is not bool or not self.turnable(inbox)):
            return None
        way = None if upright is None else 'portrait' if upright else 'landscape'
        return self.takes_grid(inbox, target.get('columns'), target.get('rows'), way)

    def given_grid(self, inbox, record):
        """The grid a screen that takes another runs on once `record` (its saved layout) reached it: that layout's, when
        the screen takes it, else the one it keeps itself. None for a screen that takes no other grid. The record comes
        from the caller: the store asks this while it holds its lock (record_grid), so this never reads the store."""
        grids = self.screen_grids(inbox)
        if not grids:
            return None
        source = record.get('sourceGrid') if isinstance(record, dict) and record.get('format') == PAGE_FORMAT else None
        given = self.takes_grid(inbox, source['columns'], source['rows']) if isinstance(source, dict) else None
        if given is not None:
            return given
        way = grids[self.wanted_way(inbox)]
        return Grid(way['columns'], way['rows'], *self.ceilings(inbox))

    def record_grid(self, inbox, record=None):
        """The grid a saved layout of this screen is counted on: the one the screen is given (given_grid, firmware
        0.53.0+), else the one it reports, its profile builds or its board has (verified_grid). The store's grid_for."""
        return self.given_grid(inbox, record) or self.verified_grid(inbox)

    def layout_grid(self, inbox, screen):
        """The grid this screen's saved layout is counted on, for a tile event, its answer and the layout sensor: the one
        the screen is given (firmware 0.53.0+, offline too and before the layout reached it), else its own."""
        return self.record_grid(inbox, self.store.get(inbox)) or self.grid_of(screen)

    def ceilings(self, inbox):
        """The most pages, tiles and top-bar items a page this screen takes: what its hello said (firmware 0.34.0+,
        page_delivery.Sender), or the last it said while it is offline (page_capabilities), else the eight pages, 64 tiles
        and six items of any screen."""
        sender = self.page_senders.get(inbox) if inbox else None
        said = lambda name: getattr(sender, name, None) or getattr(sender, 'last_' + name, None)
        return (said('max_pages') or FIRMWARE_MAX_PAGES, said('max_tiles') or FIRMWARE_MAX_TILES,
                said('max_bar_items') or FIRMWARE_MAX_BAR_ITEMS)

    def reported_grid(self, inbox):
        """The grid the screen reports itself ("Screen layout", firmware 0.2.77+), or None when it says nothing.
        verified_grid takes this one first; only this one may move a saved layout to a new grid on its own."""
        shape = (self._discovered(inbox) or {}).get('shape')
        if isinstance(shape, dict) and all(type(shape.get(k)) is int and shape[k] > 0 for k in ('columns', 'rows')):
            return Grid(shape['columns'], shape['rows'], *self.ceilings(inbox))
        return None

    def orientation_of(self, screen, profiles=None):
        """Which way this screen was built to hang, 'landscape' or 'portrait' (app 0.2.107): the LVGL_ROTATION its own
        profile says, read on the board that profile builds from. A screen that is online reports its canvas and its
        grid itself and needs none of this; an offline one gets the grid it was actually built with, so its editor
        places tiles where the screen has cells."""
        known = {**screen, 'package': screen.get('package') or self.package_of(screen, profiles)} if isinstance(screen, dict) else screen
        # A screen the editor stood up or laid down since (firmware 0.53.0+) hangs the way it was turned to.
        inbox = screen.get('id') if isinstance(screen, dict) else None
        if inbox and self.turnable(inbox):
            return self.wanted_way(inbox)
        return orientation_at(SHAPES.get(board_of(known), {}), self.built_as(screen, profiles).get('rotation'))

    def grid_of(self, screen):
        """The grid of a screen's pages (core.grid_of), with the board its profile builds from and the way it was built
        to hang filled in, so a save, an event and the message to the screen count the same cells whether the screen is
        online or not."""
        if isinstance(screen, dict) and not (screen.get('package') and screen.get('orientation') and 'built_grid' in screen):
            # The profiles once, not once per question: reading them stats every file in the ESPHome folder.
            profiles = self.firmware.profile_names()
            screen = {**screen, 'package': screen.get('package') or self.package_of(screen, profiles),
                      'orientation': screen.get('orientation') or self.orientation_of(screen, profiles),
                      'built_grid': screen.get('built_grid', self.built_as(screen, profiles).get('built_grid'))}
        return grid_of(screen).with_ceilings(*self.ceilings(screen.get('id') if isinstance(screen, dict) else None))

    def turns(self, screen):
        """The angles this screen may be turned to (core.turns_of): none on firmware that cannot turn (before 0.2.80,
        unless the screen is a Guition, which turned since 0.2.9, or already offers the Rotation entity), else the
        half turn on any glass and the quarter turns as well on a square one."""
        version = self.firmware_version(screen.get('id'), screen) or (0, 0, 0)
        entities = self.setting_entities(screen) or {}
        if board_of(screen) != 'guition' and version < ROTATION_MIN_FIRMWARE and 'rotation' not in entities:
            return ()
        return turns_of(shape_of(screen))
