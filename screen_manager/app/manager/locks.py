"""The lock of a screen (screen_lock.py, docs/LOCK.md): what locks goes along in the screen's session, and its code goes
to the screen itself."""
import json
import logging

import screen_lock
from i18n import t

LOG = logging.getLogger('screen_manager')
PORT = 6053
SECONDS = 15  # for the connection, and for the answer


class Locks:
    def boot_locks(self):
        self.locks = screen_lock.ScreenLocks(self.path.parent / 'screen-locks.json')

    def lock_sender(self, inbox, sender):
        """What a new sender asks and tells of the lock: the message that goes before every layout, and what the screen
        says of its code in its hello."""
        device = lambda: (self.screen(inbox) or {}).get('device_id')
        sender.lock_message = lambda: screen_lock.message(self.locks.get(device()))
        sender.on_lock_code = lambda code: self.locks.has_code(device(), code) if device() else None

    async def sync_lock(self, inbox):
        """What locks, to a screen that holds its layout: on its own, at once, when it changed."""
        sender = self.page_senders.get(inbox)
        if sender and sender.protocol == 2 and sender.confirmed:
            await sender.lock_changed()

    def lock_of(self, inbox):
        screen = self.screen(self.aliases.get(inbox, inbox))
        if screen is None or not screen.get('device_id'):
            raise ValueError(t('addon.errors.not_paired'))
        return screen, screen['device_id']

    def choose_lock(self, inbox, value):
        """What locks: the whole screen, and the pages by their ids. Nothing locks without a code."""
        _, device = self.lock_of(inbox)
        try:
            wanted = screen_lock.validate(value)
        except ValueError as error:
            raise ValueError(t('addon.errors.pages.fields')) from error
        if (wanted['screen'] or wanted['pages']) and not self.locks.get(device)['code']:
            raise ValueError(t('addon.errors.lock.no_code'))
        lock = self.locks.choose(device, wanted)
        self.ha.changed.set()
        self.notify()
        return lock

    async def set_lock_code(self, inbox, code):
        """A new code for a screen, or none (code None). Straight to the screen over the app's own encrypted connection:
        never through Home Assistant, whose logbook and traces keep what an action was called with."""
        screen, device = self.lock_of(inbox)
        if code is not None and not (isinstance(code, str) and screen_lock.CODE.fullmatch(code)):
            raise ValueError(t('addon.errors.lock.digits'))
        host, key = screen.get('ip') or self.entry_host(screen), self.call_api_key(screen)
        if not screen.get('online') or not host or not key:
            raise ValueError(t('addon.errors.lock.unreachable'))
        salt, sealed = screen_lock.sealed(code) if code is not None else ('', '')
        try:
            has = await send_code(host, key, salt, sealed)
        except Exception as error:  # noqa: BLE001 - whatever the connection or the screen made of it
            LOG.warning('The code of %s was not changed (%s)', screen['name'], type(error).__name__)
            raise ValueError(t('addon.errors.lock.unreachable')) from None
        if has != (code is not None):
            raise ValueError(t('addon.errors.lock.unreachable'))
        LOG.info('%s %s', screen['name'], 'has a new code' if has else 'has no code any more')
        if has:
            self.locks.has_code(device, True)
        else:
            self.locks.forget(device)  # with the code what it locked: a new one later locks nothing by itself
        self.ha.changed.set()
        self.notify()
        return self.locks.get(device)


async def send_code(host, key, salt, sealed, *, port=PORT):
    """Hand the screen its code; whether it has one afterwards."""
    from aioesphomeapi import APIClient
    client = APIClient(host, port, None, noise_psk=key, client_info='ESP Screen Manager lock')
    await client.connect(login=True)
    try:
        _, services = await client.list_entities_services()
        action = next(service for service in services if service.name == screen_lock.ACTION)
        answer = await client.execute_service(action, {'salt': salt, 'hash': sealed}, return_response=True, timeout=SECONDS)
        said = json.loads(answer.response_data) if answer and answer.success else {}
        if said.get('ok') is not True:
            raise ValueError('refused')
        return said.get('set') is True
    finally:
        await client.disconnect(force=True)
