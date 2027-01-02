"""The app at work: Home Assistant on one side, the screens on the other, and what the editor saved in between. Every
subject is a trait of its own beside this file (its state in `boot_<subject>`, then what it does); this file puts
them together."""
import asyncio
import contextlib
from pathlib import Path

import core
from manager.actions import Actions
from manager.alerts import Alerts
from manager.builds import Builds
from manager.calendars import Calendars
from manager.calls import Calls
from manager.cameras import Cameras
from manager.cards import Cards
from manager.delivery import Delivery
from manager.doorbells import Doorbells
from manager.energy import Energy
from manager.entries import Entries
from manager.grids import Grids
from manager.histories import Histories
from manager.layouts import Layouts
from manager.locks import Locks
from manager.maps import Maps
from manager.media import Media
from manager.pairing import Pairing
from manager.previews import Previews
from manager.registry import Registry
from manager.savers import Savers
from manager.screens import Screens
from manager.settings import Settings
from manager.tiles import Tiles
from manager.todos import Todos
from manager.vacuums import Vacuums


class Manager(Builds, Previews, Grids, Screens, Pairing, Registry, Settings, Layouts, Delivery, Tiles, Calendars, Todos,
              Media, Energy, Histories, Vacuums, Maps, Cameras, Savers, Cards, Actions, Alerts, Doorbells, Calls,
              Entries, Locks):
    def __init__(self, ha, path):
        self.ha, self.path = ha, Path(path)
        self.listeners = set()  # asyncio.Event per open /api/events stream
        # In this order: a subject may use what one before it set up.
        self.boot_builds()
        self.boot_previews()
        self.boot_screens()
        self.boot_entries()
        self.boot_grids()
        self.boot_pairing()
        self.boot_registry()
        self.boot_settings()
        self.boot_delivery()
        self.boot_tiles()
        self.boot_todos()
        self.boot_media()
        self.boot_energy()
        self.boot_histories()
        self.boot_vacuums()
        self.boot_maps()
        self.boot_cards()
        self.boot_cameras()
        self.boot_savers()
        self.boot_locks()
        self.boot_alerts()
        self.boot_doorbells()
        self.boot_calls()
        self.boot_actions()
        self.boot_layouts()

    def notify(self):
        for listener in self.listeners:
            listener.set()

    def loops(self):
        """What runs beside each other for as long as the app does (server.py starts them)."""
        return [self.run(), self.history_loop(), self.updates.run(), self.ahead.loop(),
                self.alert_loop(), self.doorbell_loop(), self.call_loop(), self.zoom_tile_loop(), self.zoom_moments_loop(),
                self.signal_loop(), self.tile_loop(), self.card_history_loop(), self.energy_loop(), self.robot_loop(),
                self.camera_loop(), self.card_options_loop(), self.calendar_loop(), self.todo_loop(), self.saver_menu_loop(),
                self.button_loop(), self.storage_loop(), self.media_loop(), self.pairing_loop(), self.photo_loop(),
                self.video_loop(), self.debug_sensor_loop(), self.screen_link_loop(), self.entries_loop(),
                *([self.plugins.loop(), self.plugin_loop()] if core.plugins_enabled() else [])]

    async def close(self):
        """The app stops: a build that runs is cut off, and what is kept is written."""
        await self.build_server.stop()
        await self.build_queue.close()
        task = self.firmware.task
        if task and not task.done():
            task.cancel()
            with contextlib.suppress(asyncio.CancelledError): await task
        await self.feedback.close()
        await self.reports.close()
        await self.drawer.close()
        await self.node.close()
