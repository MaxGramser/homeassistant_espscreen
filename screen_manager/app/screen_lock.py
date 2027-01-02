"""The lock of a screen (docs/LOCK.md): a code of four digits that the whole screen asks after standby, or the pages
chosen for it. What locks is kept here, per Home Assistant device, and goes to the screen in its session, before its
pages. The code is kept nowhere but in the screen: it leaves this app once, sealed with a salt, over the app's own
encrypted connection to the screen (manager/locks.py), and nothing here can say what it is.

tests/test_screen_lock.py; the screen's side is components/smart_display/glass_lock.h, whose hash this one must match."""
import hashlib
import logging
import re
import secrets

import atomic

LOG = logging.getLogger('screen_manager')

FEATURE = 'lock'           # a screen that has the lock names it in its hello
ACTION = 'set_lock_code'   # the screen's own action that takes the code
CODE = re.compile(r'[0-9]{4}')
PAGE = re.compile(r'[0-9a-f]{16}')
PAGES_MAX = 64             # more than any screen has pages, and well within one message
SALT = 16
ROUNDS = 1000              # glass_lock.h's: a stolen flash image costs a little time, which is all a short code can ask


def sealed(code, salt=None):
    """(salt, hash) of a code, in hex: what the screen keeps of it."""
    salt = secrets.token_bytes(SALT) if salt is None else salt
    digest = hashlib.sha256(salt + code.encode()).digest()
    for _ in range(ROUNDS - 1):
        digest = hashlib.sha256(salt + digest).digest()
    return salt.hex(), digest.hex()


def validate(value):
    """{'screen', 'pages'} as the editor sends it, or ValueError."""
    if not isinstance(value, dict) or set(value) != {'screen', 'pages'} or type(value['screen']) is not bool:
        raise ValueError('lock')
    pages = value['pages']
    if not isinstance(pages, list) or len(pages) > PAGES_MAX or any(not isinstance(page, str) or not PAGE.fullmatch(page) for page in pages):
        raise ValueError('lock pages')
    return {'screen': value['screen'], 'pages': list(dict.fromkeys(pages))}


class ScreenLocks:
    """What locks on every screen, and whether it has a code, by its Home Assistant device. Whether, never which."""

    def __init__(self, path):
        self.path = path
        self.locks = {}
        data = atomic.read_json(path, 1)
        for device, lock in ((data or {}).get('screens') or {}).items():
            try:
                self.locks[str(device)] = {**validate({key: lock[key] for key in ('screen', 'pages')}), 'code': lock.get('code') is True}
            except (ValueError, KeyError, TypeError, AttributeError):
                LOG.warning('A screen lock was not readable and starts over')

    def get(self, device):
        lock = self.locks.get(device) or {}
        return {'code': lock.get('code', False), 'screen': lock.get('screen', False), 'pages': list(lock.get('pages', ()))}

    def choose(self, device, value):
        return self._put(device, {**self.get(device), **validate(value)})

    def has_code(self, device, code):
        """What the screen says: it has a code, or none. A screen that lost it (erased over USB) keeps what was chosen for
        it, which locks again with the next code."""
        lock = self.get(device)
        if lock['code'] != code:
            self._put(device, {**lock, 'code': code})

    def forget(self, device):
        if device and self.locks.pop(device, None) is not None:
            self._save()

    def _put(self, device, lock):
        if any(lock.values()):
            self.locks[device] = lock
        else:
            self.locks.pop(device, None)
        self._save()
        return self.get(device)

    def _save(self):
        atomic.write_json(self.path, {'version': 1, 'screens': self.locks})


def message(lock):
    """The op `lock`: what asks the code."""
    return {'op': 'lock', 'on': 1 if lock['screen'] else 0, 'pages': lock['pages']}
