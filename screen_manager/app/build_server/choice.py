"""Which computer compiles a screen: one of the paired build servers, or this machine (docs/BUILDS.md, "On a build server").
The one place that says it; it asks nothing and keeps nothing, so every case is a test. tests/test_build_servers.py"""
from typing import NamedTuple

# A server that is being linked counts as there: a build gives its link a moment (BuildServer.compile).
THERE = ('online', 'connecting')


class Seen(NamedTuple):
    """One paired server as the choice sees it."""
    id: str
    wanted: bool = True          # on, and let in by its owner
    connection: str = 'online'
    fits: bool = True            # it can install the ESPHome this app builds with
    taken: bool = False          # a build of this app is on it
    queued: bool = False         # it builds for someone else, or has work waiting
    link: int = 1                # which link this is: one more each time it is linked anew


class Choice(NamedTuple):
    """`kind`: 'server' (build on the server `id`), 'wait' (for the server `id`, and why in `reason`: 'busy', or as
    why_not), 'here' (`reason`: why no server builds it, None when nobody asked for one), or 'nowhere' (this machine does
    not build, and every server turned this build down)."""
    kind: str
    id: str | None = None
    reason: str | None = None


def choose(servers, here=True, tried=()):
    """The first that can of `servers`, which come in the order the person gave them; only those that are on count. One
    that builds for someone else is passed by while another is free, and so is one whose link is only being made.

    All that can are taken: it waits for the first to come free. None can: it is built here. With this machine switched
    off (`here` False) it waits for a server instead, as long as it takes.

    `tried`: {server: the link it was lost on, or None for never again}, the servers this build was on already. A server
    that was lost counts again once it is linked anew. `tried` None: no server can make this build."""
    asked = [server for server in servers if server.wanted]
    tried = dict.fromkeys(server.id for server in asked) if tried is None else dict(tried)
    left = [server for server in asked if tried.get(server.id, 0) is not None]
    able = [server for server in left if server.connection in THERE and server.fits and tried.get(server.id) != server.link]
    free = [server for server in able if not server.taken]
    if free:
        return Choice('server', min(free, key=lambda server: (server.connection != 'online', server.queued)).id)
    if able:
        return Choice('wait', able[0].id, 'busy')
    if here or not asked:
        return Choice('here', reason=next((why_not(server) for server in left if server.id not in tried), None))
    return Choice('wait', left[0].id, why_not(left[0])) if left else Choice('nowhere')


def why_not(server):
    """Why a server that is on does not build now."""
    if not server.fits:
        return 'provision'
    return server.connection if server.connection in ('refused', 'mismatch') else 'offline'
