"""One screen as the editor knows it: its layout, what it reported, what it can do and what is left to do with it. Each
subject adds its own fields to the screen Manager.screens() found; routes/inventory.py sends the lot.
tests/test_page_api.py and tests/test_web_api.py read it over the app's own address."""
import time

import button as button_tile
import calls
import core
import energy_history
import feedback
import i18n
import picture_question
import screen_lock
import screen_saver
import text_tile
import todo_feed
import zoom_calls
from core import (alert_service, BOARD_KEYS, board_of, can_standby, COVER_WINDOW, firmware_features, has_module, is_paper,
    SCENE_TILES, MEDIA_TAKEOVER_FEATURE, PLACES_FEATURE, SCREENSAVER_MIN_FIRMWARE, SECTIONS_FEATURE, shape_of, SHAPES, TAKEOVER_FEATURE, update_in_tessera, version_text)
from i18n import screen_t, shown, t
from page_layout import fingerprint

# What a screen reports stays English, the app reads it (protocol); the editor shows it in its own language (app 0.2.90).
SCREEN_STATUS_WORDS = {'Synced': 'synced', 'Loading tiles': 'loading_tiles', 'Layout received': 'layout_received',
                       'Resend needed': 'resend_needed', 'Ready for tile configuration': 'ready'}
PAGE_DELIVERY_WORDS = {'Saved, waiting for screen': 'saved', 'Applying': 'applying', 'Applied': 'applied'}
MIGRATION_ERRORS = ('addon.errors.pages.source_grid', 'addon.errors.pages.migration_unreadable')


def status_text(status):
    """A screen's status for the editor: its protocol words in the editor's language, ours as they were made."""
    status = shown(status)
    if isinstance(status, str) and not isinstance(status, i18n.Text):
        if status.startswith('Session:'):
            return t('addon.status.screen.ready')
        if status in SCREEN_STATUS_WORDS:
            return t(f'addon.status.screen.{SCREEN_STATUS_WORDS[status]}')
        if status.startswith('Error: '):
            return t('addon.status.screen.error', reason=status[len('Error: '):])
    return status


def document_view(record):
    """A stored layout as the editor opens it; one from before pages says what its conversion takes, or why it fails."""
    if not record or record['format'] != 'legacy-v1':
        return record
    error = record.get('migrationError')
    return {**record, 'migrationRevision': fingerprint(record['payload']),
            'migrationError': t(error if error in MIGRATION_ERRORS else 'addon.errors.pages.migration_unreadable')}


class ScreenView:
    """The screens of one answer to the editor: what they share (the profiles) is read once."""

    def __init__(self, manager, plugins):
        self.manager = manager
        self.plugins = plugins   # whether this app has plugins at all (Editor.features)
        self.profiles = manager.firmware.profile_names()

    def fill(self, screen):
        record = self.manager.store.get(screen['id'])
        self.name(screen)
        self.board(screen)
        self.pages(screen, record)
        self.settings(screen)
        self.delivery(screen)
        self.firmware(screen)
        self.shape(screen, self.manager.record_grid(screen['id'], record))
        self.hardware(screen)
        self.tiles(screen)
        self.events(screen)
        self.limits(screen)
        self.questions(screen)

    def hello(self, screen):
        """What the screen's own hello said it draws; nothing while it has said none."""
        return getattr(self.manager.page_senders.get(screen['id']), 'features', None) or ()

    def name(self, screen):
        # The editor's own name for the screen (app 0.4.2); `ha_name` is what Home Assistant calls it.
        screen['ha_name'] = screen['name']
        screen['name'] = self.manager.labels.get(screen.get('device_id')) or screen['name']

    def board(self, screen):
        """Which board it is and how that was built, first of all: the other subjects go by it. A screen that says nothing
        about itself (offline, an older firmware) is known by the YAML its profile builds from."""
        screen['package'] = self.manager.package_of(screen, self.profiles)
        screen['board'] = board_of(screen)
        # Which way it was built to hang (app 0.2.107): a screen standing up has another canvas and another grid.
        screen['orientation'] = self.manager.orientation_of(screen, self.profiles)
        # The grid it was built with, when its own YAML chose one (app 0.4.31 rows, app 0.4.85 columns and rows).
        screen['built_grid'] = self.manager.built_as(screen, self.profiles).get('built_grid')

    def pages(self, screen, record):
        """Its saved layout, the grids it takes and whether the screen can take pages at all."""
        inbox = screen['id']
        # A screen without tiles yet: the title the screen itself shows without one, in its language (app 0.2.90).
        screen['layout'] = self.manager.layouts.get(inbox, {'title': screen_t('screen.status.home'), 'tiles': []})
        screen['page_document'] = document_view(record)
        source = self.manager.record_grid(inbox, record)
        screen['source_grid'] = {'columns': source.columns, 'rows': source.rows} if source else None
        # The grids it takes each way its glass hangs (firmware 0.53.0+): the editor offers them beside the mockup,
        # and which way it is to hang on glass that turns ('landscape' or 'portrait', None on square glass).
        screen['grids'] = self.manager.screen_grids(inbox)
        screen['hang'] = self.manager.wanted_way(inbox) if self.manager.turnable(inbox) else None
        sender = self.manager.page_sender(inbox, screen)
        screen['tile_sizes'] = (sorted(sender.tile_sizes if sender.protocol is not None else sender.last_tile_sizes)
                                if sender else ['single', 'wide', 'full'])
        screen['page_capability'] = ('offline' if not screen.get('online') or not sender or sender.protocol is None
                                     else 'ready' if sender.protocol == 2 else 'update_screen')
        screen['page_last_capability'] = {2: 'ready', 1: 'update_screen'}.get(sender.last_protocol) if sender else None
        screen['page_delivery'] = sender.phase if sender else 'waiting'
        screen['page_saved_revision'] = record.get('revision') if record else None
        screen['page_applied_revision'] = self.manager.sent.get(inbox, {}).get('saved_revision')

    def settings(self, screen):
        screen['settings'] = self.manager.settings_view(screen)
        said = self.hello(screen)
        # The screensaver (app 0.4.48): the choice, whether this screen's firmware takes one, whether its board
        # draws pictures (else the clock alone) and whether it goes into standby at all.
        screen['screensaver'] = {
            **self.manager.savers.get(screen.get('device_id')),
            'ready': (self.manager.firmware_version(screen['id'], screen) or (0, 0, 0)) >= SCREENSAVER_MIN_FIRMWARE,
            'pictures': bool(picture_question.box(screen, 'full')), 'standby': can_standby(screen),
            # The clock's faces where the board has their module (docs/MODULES.md).
            'faces': has_module(screen, screen_saver.MODULE),
            # The weather behind it, where the board draws a sky and its glass is lit.
            'skies': has_module(screen, SCENE_TILES) and not is_paper(screen),
            # The photos step where the screen's firmware takes it (app 0.4.89); `photos` is the choice's own folder,
            # pace, order and fit.
            'photos_step': screen_saver.PHOTOS_FEATURE in said,
            # And the album on its SD card, where the firmware shows that too.
            'card_photos': screen_saver.CARD_FEATURE in said}

        # The lock (docs/LOCK.md): whether its firmware has one, whether it has a code, and what asks it.
        sender = self.manager.page_senders.get(screen['id'])
        known = sender.known_features() if sender else None
        screen['lock'] = {**self.manager.locks.get(screen.get('device_id')), 'ready': screen_lock.FEATURE in (known or ())}

    def delivery(self, screen):
        """Where its tiles are: our own word for the way there, and what the screen says itself."""
        # Our own word for a screen that reports nothing, in the editor's language (app 0.2.90).
        status = self.manager.status.get(screen['id'])
        word = PAGE_DELIVERY_WORDS.get(status) if isinstance(status, str) else None
        screen['delivery'] = (t(f'addon.status.{word}') if word
                              else shown(status) if status else t('addon.status.first_tiles'))
        # The layout went out and the screen says it holds it: nothing to report, so the editor shows no
        # delivery line at all (app 0.2.108); anything else is worth a line.
        screen['in_sync'] = ((status == 'Applied' and screen['page_saved_revision'] == screen['page_applied_revision'])
                             or (bool(status) and getattr(status, 'key', None) == 'addon.status.sent'
                                 and shown(screen.get('status')) == 'Synced'))
        screen['status'] = status_text(screen.get('status'))
        # Its Wi-Fi: the signal, how often it fell away today and whether that lasts (screen_link.py).
        screen['link'] = self.manager.screen_links.told(screen.get('device_id'), time.time())

    def firmware(self, screen):
        screen['update'] = self.manager.updates.state_for(screen, self.profiles)
        # The API key its YAML carries (app 0.2.132), so it can be copied again after pairing: Home Assistant asks
        # for it again when the integration is removed and re-added, or the screen is paired with another HA.
        profile, _ = self.manager.updates.resolve(screen, self.profiles)
        screen['api_key'] = (self.profiles.get(profile) or {}).get('api_key') if profile else None
        # Its last image against its slot on a 4 MB board: what the editor says is left for a plugin (PLUGINS.md).
        screen['firmware_image'] = self.manager.firmware.image_room(profile, screen.get('flash')) if profile else None
        # A screen with 4 MB of flash that still has ESPHome's partition table (app 0.4.82): the editor says to update
        # it in Tessera, which moves the table; ESPHome Device Builder's update does not fit its slot.
        screen['update_in_tessera'] = update_in_tessera(screen)
        # What the editor may offer this screen, by the firmware the app's own checks go by (app 0.2.78) and the
        # grid of its pages: an offline screen keeps its tiles, and the editor needn't know the version rules.
        version = self.manager.firmware_version(screen['id'], screen)
        screen['firmware_known'] = version_text(version)
        screen.update(firmware_features(version, self.manager.grid_of(screen)))

    def shape(self, screen, source):
        """What it looks like: the editor draws its mockup and places tiles on this grid."""
        # The inks its glass prints with now (core.inks_of): its own word where it says one, since a panel's
        # greys are a setting of the board (Greys) its owner may have turned; what its board starts with
        # otherwise (core.inks_at_first). Its Preview and its picture on the overview are drawn in these (inksOf in
        # the editor).
        shape = {**shape_of(screen), 'inks': core.inks_of(screen)}
        # A screen that takes another grid runs on the one its saved layout gives it, offline too (firmware 0.53.0+):
        # the mockup shows that grid, not the one the screen reported before the layout reached it.
        if screen['grids'] and source:
            shape.update(columns=source.columns, rows=source.rows)
            # And the way it is to hang, before it turned: the other way round, the canvas is the other way round.
            if screen['hang'] and (screen['hang'] == 'portrait') != screen['grids']['upright']:
                shape.update(width=shape['height'], height=shape['width'])
        screen['shape'] = shape

    def hardware(self, screen):
        # Whether it has a battery for the top bar (firmware 0.41.0): what its hello said, else its board.
        screen['battery'] = self.manager.has_battery(screen)
        screen['live_camera'] = self.manager.live_camera(screen)
        # What its hardware can do, from its last hello (firmware hw.h): the editor marks a live camera beyond its
        # live tiles at once (caps.live_tiles) as one that shows a picture every 15 seconds.
        screen['caps'] = self.manager.caps_of_screen(screen)
        # Whether the board draws pictures (camera tiles, an alert's snapshot, an album cover): the boards with
        # memory for them say so with their camera sizes (boards.json); the firmware that draws them is a
        # separate question the editor asks by version, so an older screen still learns what an update brings.
        screen['pictures'] = bool(picture_question.board_boxes(board_of(screen)))
        # Its SD card (docs/STORAGE.md): None where the editor has no Storage tab.
        screen['storage'] = self.manager.storage_view(screen)

    def tiles(self, screen):
        """What only some boards draw (docs/MODULES.md): the editor offers it there alone. A board that has a module may
        still run a firmware from before it, so what the screen itself says it draws has a field of its own."""
        said = self.hello(screen)
        inks = SHAPES.get(board_of(screen), {}).get('inks')   # a glass of ink, which mixes no shades and moves nothing
        # The Dock: "Show in Dock" on a page.
        screen['dock'] = has_module(screen, 'dock')
        # Sections on a page (docs/PAGES.md "Sections"); `sections_drawn`: the screen draws them now.
        screen['sections'] = has_module(screen, 'sections')
        screen['sections_drawn'] = SECTIONS_FEATURE in said
        # Its console and widget column; `places_drawn`: the screen draws them now.
        screen['places_drawn'] = PLACES_FEATURE in said
        # A plugin's tile over the whole page that draws behind the bars too; `takeover_drawn`: the screen does it now.
        screen['takeover'] = has_module(screen, 'takeover')
        screen['takeover_drawn'] = TAKEOVER_FEATURE in said
        # A media player over the whole page that does the same (docs/MEDIA_SHOW.md); never on a glass of ink.
        screen['media_takeover'] = screen['takeover'] and not inks
        screen['media_takeover_drawn'] = MEDIA_TAKEOVER_FEATURE in said
        # A vacuum's larger tile (docs/VACUUM.md, "A larger tile"): its map, rooms and routines. A screen whose hello
        # lacks vacuum_tile gets the keys (catalogue screen else). Its floor ("A floor") moves, so a glass of ink has none.
        screen['vacuum_tile'] = has_module(screen, 'vacuum_card')
        screen['vacuum_floor'] = screen['vacuum_tile'] and not inks
        # The template tile (docs/TEXT_TILE.md).
        screen['text_tiles'] = has_module(screen, text_tile.FEATURE)
        # Used today and Solar today (docs/ENERGY_HISTORY.md).
        screen['energy_tiles'] = has_module(screen, energy_history.FEATURE)
        # The Call tile: only a screen that says it can (a build of the full tier without live pictures, a microphone or
        # a speaker has the module and cannot).
        screen['call_tiles'] = calls.FEATURE in said
        # Whether its firmware does a tap or a hold someone chose on any tile (docs/BUTTON.md); None before its hello.
        screen['tile_press'] = button_tile.TILE_FEATURE in said if said else None
        # A Call tile may stand for the next Zoom meeting (docs/ZOOM.md): with a bridge, on firmware that says so.
        screen['zoom_tiles'] = self.manager.zoom.ws is not None and zoom_calls.FEATURE in said
        # The to-do card (docs/TODO.md): 8 MB of flash or more.
        screen['todo_lists'] = has_module(screen, todo_feed.MODULE)
        # A text's field (docs/TEXT_ENTITY.md): the editor says that any other board shows the value only.
        screen['text_edit'] = has_module(screen, 'text_edit')
        # A light's presets (docs/LIGHT_PRESETS.md).
        screen['light_presets'] = has_module(screen, 'light_presets')
        # The clock library (docs/CLOCK_FACES.md): the editor shows such a board's clock tile as the firmware draws it.
        screen['clock_library'] = has_module(screen, screen_saver.MODULE)
        # A cover drawn as a window (docs/COVERS.md), on a glass that has shades to mix.
        screen['cover_window'] = has_module(screen, COVER_WINDOW) and not inks
        # A light as its glow and the weather as its sky (docs/SCENES.md): a tile's choice there, on a lit glass.
        screen['scene_tiles'] = has_module(screen, SCENE_TILES) and not inks

    def events(self, screen):
        screen['alert_action'] = alert_service(screen.get('node'))
        screen['dismiss_action'] = alert_service(screen.get('node'), 'dismiss_alert')
        screen['doorbell'] = self.manager.doorbell_kind(screen)

    def limits(self, screen):
        # The memory it has for its tiles and what each costs (firmware 0.34.0+): the editor shows how full it is.
        screen['memory'] = self.manager.memory(screen['id'])
        # The items a page's top bar takes (firmware 0.34.0+ says more on a board with room): the editor's limit.
        screen['bar_limit'] = self.manager.grid_of(screen).bar_items

    def questions(self, screen):
        """What the editor asks its owner, above the screen."""
        screen['feedback'] = self.feedback(screen)
        # How a plugin it runs works for you (docs/PLUGINS.md, "Likes, ratings and counting"): the stars card.
        screen['plugin_ask'] = self.manager.plugins.ask_card(screen) if self.plugins else None
        # A plugin for hardware its board has (plugin_defaults.py): suggested once, above the screen.
        screen['plugin_suggest'] = self.manager.plugins.suggest_card(screen) if self.plugins else None
        # Its board's own steps (docs/BOARD_STEPS.md): what is left to do with it beyond its firmware, and what is done.
        screen['steps'] = self.manager.steps_of_screen(screen)

    def feedback(self, screen):
        """Does it work as you expect (app 0.3.10): only for a board the website knows, and never the key."""
        asked = self.manager.feedback
        board, device = screen['board'] if screen['board'] in BOARD_KEYS else None, screen.get('device_id')
        if not board or not device or asked.readonly:
            return None
        if screen.get('online'):
            asked.seen_usable(device)
        return {**asked.view(device), 'board': board, 'model': (SHAPES.get(board, {}).get('catalog') or {}).get('model'),
                'versions': self.manager.feedback_versions(screen), 'privacy': feedback.PRIVACY_URL}
