"""What a build server says and what a person fills in, read with care, and the three ways a step with one can end.
tests/test_build_server.py"""
import re

PORT = 6055
PATH = '/remote-build/peer-link'
NAME_MAX = 128

# Why a build ran here after all, for its log (in English, as the rest of a build's log); the page has its own words for
# each (editor.build.server.fallback.<reason>).
FALLBACK_NOTES = {
    'offline': 'the build server is not reachable right now.',
    'refused': 'the build server no longer knows this app; pair it again in Settings.',
    'mismatch': 'the build server answered with another key than the one you checked; pair it again in Settings.',
    'unavailable': 'this app cannot talk to a build server here.',
    'lost': 'the link to the build server dropped during the build.',
    'refused_job': 'the build server did not take the build.',
    'provision': 'the build server could not install the ESPHome this app builds with; update ESPHome on the build server.',
    'cancelled': 'the build was stopped on the build server.',
    'fetch': 'the firmware did not come back from the build server.',
    'bundle': 'the YAML could not be packed for the build server.',
}
NOT_HERE = 'No build server could build this, and building on this Home Assistant is switched off; see the log.'
# What went wrong before anything left this machine: another server would hit the same.
OWN_TROUBLE = ('bundle', 'unavailable')


class Fallback(Exception):
    """The server could not build this one (offline, refused it, the link dropped): another server or this machine does.
    `args[0]` is the reason's key, `detail` what the server or the link said."""

    def __init__(self, reason, detail=''):
        super().__init__(reason)
        self.reason, self.detail = reason, detail


class Failed(Exception):
    """The server built it and the build failed: the log says why, and the same YAML fails here too."""


class Refused(Exception):
    """A pairing step the person can act on: `args[0]` is the reason's key (addon.errors.build_server.<key>)."""


def text_of(value, limit=NAME_MAX):
    return value.strip()[:limit] if isinstance(value, str) else ''


# How much of what a server said of a failed build is kept, and how much of that is its start.
SAID_MAX, SAID_HEAD = 1500, 110


def said(value):
    """What a server said of a build it could not make, kept at both ends when it is long. It starts with the server's
    own sentence ("failed to install esphome==... (exit 1):") and goes on with the end of what it ran, and a pip run
    that failed says why in its last lines, after pages of what it collected: cut at 300 characters from its start,
    all that was left of a real one was the packages pip had found (2026-11-28). The end kept is long enough for pip's
    account of a conflict ("The conflict is caused by:" and what follows it). A password in an index's address
    (`https://user:secret@host/simple`) is taken out: the text goes to the page."""
    if not isinstance(value, str):
        return ''
    value = re.sub(r'://[^/\s:@]+:[^/\s@]+@', '://', value.strip())
    if len(value) <= SAID_MAX:
        return value
    return value[:SAID_HEAD].rstrip() + ' ... ' + value[-(SAID_MAX - SAID_HEAD - 5):].lstrip()


def version_of(value):
    return value if isinstance(value, str) and re.fullmatch(r'[0-9][0-9A-Za-z.+-]{0,40}', value) else ''


def host_of(value):
    value = text_of(value, 253)
    if not re.fullmatch(r'[A-Za-z0-9]([A-Za-z0-9.-]*[A-Za-z0-9])?|\[?[0-9A-Fa-f:.]+\]?', value or '-'):
        raise Refused('host')
    return value.strip('[]')


def port_of(value):
    try:
        port = int(value if value not in (None, '') else PORT)
    except (TypeError, ValueError):
        raise Refused('port') from None
    if not 1 <= port <= 65535:
        raise Refused('port')
    return port


def url_of(host, port):
    return f'ws://[{host}]:{port}{PATH}' if ':' in host else f'ws://{host}:{port}{PATH}'
