"""The SD cards of the screens, for storage.py (docs/STORAGE.md)."""
import asyncio
import logging

import core
import storage
from core import board_of, shape_of, SHAPES
from i18n import t

LOG = logging.getLogger('screen_manager')


class Cards:
    def boot_cards(self):
        # The SD cards of the screens (docs/STORAGE.md): their jobs, and the files on their way.
        self.storage = storage.Storage(self.storage_send, self.storage_base, self.storage_online, self.storage_glass, self.notify)
        self.storage.album_changed = lambda: self.ha.changed.set()  # the screensaver may show its photos now, or no more

    # ----- The SD card (storage.py, docs/STORAGE.md) -----
    async def storage_send(self, inbox, message):
        """The knock: a link in the screen's session, as a camera's answer is."""
        sender = self.page_senders.get(inbox)
        if not sender or not sender.session or not sender.confirmed:
            return False
        return await sender.auxiliary(message, session=sender.session, revision=sender.confirmed)

    async def storage_base(self, inbox):
        return await self.link_base(self.screen(inbox))

    def storage_online(self, inbox):
        sender, screen = self.page_senders.get(inbox), self.screen(inbox)
        return bool(screen and screen.get('online') and sender and sender.confirmed and storage.FEATURE in sender.features)

    def storage_glass(self, inbox):
        shape = shape_of(self.screen(inbox) or {})
        return shape.get('width') or 800, shape.get('height') or 480

    def storage_view(self, screen):
        """What the editor knows of a screen's SD card before anything is asked of the card: None for a screen without a
        slot, and for one whose firmware cannot manage it while no firmware that can is out (storage.MIN_FIRMWARE)."""
        inbox = self.aliases.get(screen.get('id'), screen.get('id'))
        sender = self.page_senders.get(inbox)
        known = (sender.known_features() if sender else None) or ()
        if storage.FEATURE in known:
            return {'ready': True, 'card': self.storage.desk(inbox).card, 'layout': bool(inbox in self.layouts)}
        slot = 'sd_card' in (SHAPES.get(board_of(screen), {}).get('features') or ())
        if slot and storage.MIN_FIRMWARE and (core.parse_firmware(self.updates.target_for(screen)) or (0,)) >= storage.MIN_FIRMWARE:
            return {'ready': False, 'card': None, 'layout': True}
        return None

    def storage_screen(self, inbox):
        """The inbox of a screen whose card can be asked now. Raises storage.Fault."""
        inbox = self.aliases.get(inbox, inbox)
        if self.screen(inbox) is None:
            raise ValueError(t('addon.errors.not_paired'))
        if not self.storage_online(inbox):
            raise storage.Fault('layout' if self.screen(inbox).get('online') and inbox not in self.layouts else 'offline')
        return inbox

    async def storage_loop(self):
        """A card came or went (storage.EVENT): the screen says the rest when it is pinged."""
        while True:
            self.storage.tidy()
            try:
                data = await asyncio.wait_for(self.ha.storage_events.get(), 30)
            except TimeoutError:
                continue
            try:
                device = data.get('device_id') if isinstance(data, dict) else None
                screen = next((one for one in self.screens() if device and one.get('device_id') == device), None)
                if screen and self.sent.get(screen['id']):
                    await self.ping(screen['id'], screen)
            except Exception as error:  # noqa: BLE001 - the next ping tells as well
                LOG.info('A change of an SD card was not read (%s)', type(error).__name__)
