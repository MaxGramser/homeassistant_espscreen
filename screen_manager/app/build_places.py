"""Where the builds of the line run (docs/BUILDS.md, "Several builds at once"): this machine, and every build server.

This machine has two places. ESPHome has one (`MACHINE`: an upload, a check, packing the YAML for a server): two of its
commands at once would share the folders it fetches packages into. Heavy work has the other (`WORK`: a compile here, the
drawing of a plugin). A compile here takes both, so nothing else runs beside it. Each build server has one place.

A build asks for what its next part needs (`NEEDS`) and gives back what it no longer needs by asking, so a build never
waits for a place while another waits for the one it keeps. The one exception packs its YAML with its server kept, and
whoever has this machine then never waits for a server with it.

Who asks first is served first, and a build that has started goes before one that waits in the line. What cannot be given
yet keeps its place on this machine from those after it, so a compile here is never passed by for ever. tests/test_build_servers.py"""
import asyncio

from build_server.choice import Choice

MACHINE, WORK = 'machine', 'work'
HERE = frozenset((MACHINE, WORK))
NEEDS = ('compile', 'machine', 'pack', 'drawing')


class Places:
    """Who is where. `servers` gives the paired build servers (build_server.BuildServers), None without."""

    def __init__(self, servers=lambda: None):
        self.servers = servers
        self.taken = {}     # place -> the build that has it; a server's place is its id
        self.asking = []    # [(build, need, tried, its answer)]: builds that started and wait for a place, in order

    def of(self, build):
        """The places a build has."""
        return {place for place, holder in self.taken.items() if holder is build}

    def at(self, place):
        return self.taken.get(place)

    def leave(self, build, keep=()):
        for place in self.of(build) - set(keep):
            del self.taken[place]

    def compiles_elsewhere(self):
        """Whether builds go to a server and none compiles here: a drawing may then run beside this machine's ESPHome."""
        servers, worker = self.servers(), self.taken.get(WORK)
        return bool(servers and servers.wanted()) and (worker is None or worker.by == 'drawing')

    def choice(self, build, tried=()):
        """Where a compile of this build goes now (build_server/choice.py)."""
        servers = self.servers()
        if servers is None:
            return Choice('here')
        return servers.choose(tried, {place for place, holder in self.taken.items() if holder is not build})

    def wants(self, build, need, tried=()):
        """The places a need takes now; None while it waits for a server."""
        if need == 'compile':
            choice = self.choice(build, tried)
            return {'server': {choice.id}, 'wait': None, 'here': HERE, 'nowhere': frozenset()}[choice.kind]
        if need == 'drawing':
            return {WORK} if self.compiles_elsewhere() else HERE
        if need == 'pack':
            return {MACHINE} | (self.of(build) - HERE)
        return {MACHINE}

    def give(self, build, need, tried=(), kept=frozenset()):
        """Gives a build what it needs when that is free, and what it had is free then. `kept`: places of this machine
        that a build before it waits for. True when it was given."""
        places = self.wants(build, need, tried)
        if places is None or places & kept or any(self.taken.get(place, build) is not build for place in places):
            return False
        self.leave(build, places)
        self.taken.update(dict.fromkeys(places, build))
        return True

    def ask(self, build, need, tried=()):
        """A build that started asks for a place: what it does not need meanwhile is free at once. The future is done once
        it has it."""
        self.leave(build, self.of(build) - HERE if need == 'pack' else ())
        answer = asyncio.get_running_loop().create_future()
        self.asking.append((build, need, tried, answer))
        return answer

    def serve(self):
        """Gives the builds that started what is free, in order. What they still wait for of this machine is returned: it
        is kept from the builds in the line."""
        kept = set()
        for asked in list(self.asking):
            build, need, tried, answer = asked
            if answer.done():
                self.asking.remove(asked)   # it was cancelled while it waited
            elif self.give(build, need, tried, kept):
                self.asking.remove(asked)
                answer.set_result(None)
            else:
                kept |= (self.wants(build, need, tried) or set()) & HERE
        return kept

    def waits(self, build, need):
        """(the server it waits for, why) of a build that waits for one to compile on; None for any other."""
        asked = next((asked for asked in self.asking if asked[0] is build), None)
        need, tried = asked[1:3] if asked else (need, ())
        choice = self.choice(build, tried) if need == 'compile' else None
        return (self.servers().find(choice.id), choice.reason) if choice and choice.kind == 'wait' else None

    def drop(self, build):
        """The build ended: everything it had is free, and it asks for nothing."""
        self.leave(build)
        self.asking = [asked for asked in self.asking if asked[0] is not build]


class Seat:
    """One build's own way to the places, as its ESPHome jobs ask for them (firmware/job.py)."""

    def __init__(self, queue, build):
        self.queue, self.build = queue, build

    async def compile(self, tried):
        """(the server this compile goes to or None, the choice): 'server', 'here' or 'nowhere' (build_server/choice.py)."""
        places = self.queue.places
        while True:
            await self.queue.take(self.build, 'compile', tried)
            mine, choice = places.of(self.build), places.choice(self.build, tried)
            if mine - HERE:
                number = next(iter(mine - HERE))
                if server := places.servers().find(number):
                    return server, Choice('server', number)
                places.leave(self.build)   # removed since: ask again
            elif mine:
                return None, Choice('here', reason=choice.reason if choice.kind == 'here' else None)
            elif choice.kind == 'nowhere':
                return None, choice

    async def machine(self):
        await self.queue.take(self.build, 'machine')

    def packing(self):
        return Packing(self.queue, self.build)

    def compiled(self):
        """The firmware came back: its server is free. This machine stays the build's until its next part. After a compile
        that failed the server stays too, until the build ends: the rest of its round must not start on it."""
        self.queue.leave(self.build, HERE)


class Packing:
    """This machine's ESPHome for a moment, with the build's server kept."""

    def __init__(self, queue, build):
        self.queue, self.build = queue, build

    async def __aenter__(self):
        await self.queue.take(self.build, 'pack')

    async def __aexit__(self, *_):
        self.queue.leave(self.build, self.queue.places.of(self.build) - HERE)
