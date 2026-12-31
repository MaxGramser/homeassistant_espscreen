"""What builds and updates a screen's firmware, and what of it the editor is told (docs/BUILDS.md)."""
import os

import build_files
import build_logs
import build_memory
import build_server
import board_numbers
import community_boards
import own_boards
import plugins
from build_queue import FOR_NO_SCREEN, BuildQueue
from firmware import Firmware
from home_assistant.neighbours import neighbours
from updates import Updater


class Builds:
    def boot_builds(self):
        self.firmware = Firmware(os.environ.get("ESPHOME_CONFIG", "/homeassistant/esphome"), self.path.parent)
        # The app's one build line (docs/BUILDS.md): updates, plugin builds, New screen and Firmware & USB wait in it.
        self.build_queue = self.firmware.builds = BuildQueue(self)
        # Every build's log kept on disk, also past a restart of the app (build_logs.py, docs/BUILDS.md "Kept logs").
        self.build_logs = build_logs.BuildLogs(self.path.parent)
        # The build server builds go to first when it is on (build_server/, docs/BUILDS.md "On a build server").
        self.build_server = self.firmware.server = build_server.BuildServer(self.path.parent, self.notify)
        self.build_server.neighbours = lambda: neighbours(self.ha)
        # What the builds leave in /data, and the clean-up the owner starts or turns on (build_files.py, docs/BUILDS.md).
        self.build_files = build_files.BuildFiles(self.build_queue, self.path.parent, self.notify,
                                                  self.firmware.unfetched_folders)
        # Plugins (docs/PLUGINS.md): which exist, which each screen runs, their files and their tiles' data.
        self.plugins = plugins.Plugins(self, self.path.parent, self.firmware.root)
        # The boards someone added themselves, and the list of those other people keep up (docs/OWN_BOARDS.md).
        self.own_boards = own_boards.OwnBoards(
            self.path.parent, self.firmware.root, self.firmware, self.plugins._github,
            community_boards.CommunityBoards(self.path.parent, self.plugins._read_repository_file, self.plugins.read_bytes))
        # The likes, stars and homes of those boards (board_numbers.py).
        self.board_numbers = board_numbers.BoardNumbers(self.path.parent, self.own_boards, self.plugins._read_repository_file)
        self.updates = Updater(self, self.path.parent / 'updates.json')
        # The chip revision a build of a profile is made for, when no cable says it (docs/CHIP_REVISIONS.md).
        self.firmware.chip_of = self.chip_of_profile
        self.firmware.address_of = self.address_of_profile

    def build_room(self):
        """The memory a build here would have against what its heaviest file needs (build_memory.py), and whether the
        build server takes the builds: `tight` when a build here may fail or slow Home Assistant down."""
        free = build_memory.available_mb(getattr(self.firmware, 'MEMINFO', '/proc/meminfo'),
                                         getattr(self.firmware, 'CGROUP', '/sys/fs/cgroup'))
        server = bool(getattr(self, 'build_server', None) and self.build_server.wanted())
        return {'free_mb': free, 'need_mb': build_memory.HEAVY_MB, 'server': server,
                'tight': bool(free is not None and free < build_memory.HEAVY_MB and not server)}

    def builds(self, screens, profiles=None):
        """What is being built for each screen right now, whoever asked for it (the build line, docs/BUILDS.md): one record
        per screen, so the editor tracks every build in one place (its store, `buildOf`) and shows it wherever it fits.
        `by` is what the build is: `update` (the firmware update, its phase in `phase`), `plugins` (a plugin build,
        `plugins` names what it adds; an update brings them too when the two were asked together) or `install` (New screen,
        Firmware & USB). `state` is `queued` (with its turn, `place`) or `running`; `stage` is ESPHome's step of the build
        that runs now, the same the update's progress reads. `id` is the build's own, which the firmware answer
        (api/firmware `builds`) names with its outcome once it ended. A YAML check and a drawing put nothing on a screen and have no record; a
        screen with nothing on the way has none either."""
        if profiles is None:
            profiles = self.firmware.profile_names()
        line = self.build_queue
        out = {}
        for screen in screens:
            inbox = screen['id']
            profile, _ = self.updates.resolve(screen, profiles)
            build = next((b for b in line.on_the_way() if b.by not in FOR_NO_SCREEN and (b.screen == inbox or (profile and b.file == profile))), None)
            if build is None:
                continue
            view = line.view(build)
            record = {'id': build.id, 'by': build.by, 'state': view['state'], 'file': build.file or profile,
                      'stage': view.get('stage') if view['state'] == 'running' else None}
            if build.by == 'update':
                record['phase'] = build.phase if view['state'] == 'running' else None
            elif build.phase and view['state'] == 'running':
                # A plugin build waiting for the screen to say it runs what was built (Plugins._verify).
                record['phase'] = build.phase
            if build.plugins['add'] or build.by == 'plugins':
                record['plugins'] = list(build.plugins['add'])
            if view['state'] == 'queued':
                record['place'] = view['place']
            # On the build server (build_server/): its name and step, or why it builds here after all.
            record.update({key: view[key] for key in ('where', 'server', 'remote', 'fallback') if view.get(key)})
            out[inbox] = record
        return out

    def pending_profiles(self, screens, profiles):
        """ESP Screens profiles without a paired screen: flashed but not yet added in Home Assistant, or not flashed yet.

        Pairing happens in Home Assistant itself, outside this page; the sidebar shows these so nobody wonders
        where the freshly flashed screen went. Until Home Assistant has answered once after a start, no paired screen is
        known yet: every profile would look like one waiting, and its Remove would take a paired screen's YAML, so none
        is listed until then (app 0.4.32)."""
        if not self.ha.online and not getattr(self.ha, 'registry', None):
            return []
        nodes = {s.get('node') for s in screens}
        devices = {s.get('device') for s in screens}
        installed = getattr(self.firmware, 'installed', set())
        downloaded = getattr(self.firmware, 'downloaded', set())
        reached, override = getattr(self.firmware, 'reached', None), getattr(self.firmware, 'has_override', None)
        return [{'file': file, 'node': meta['node'], 'friendly': meta.get('friendly') or meta['node'] or file,
                 'installed': file in installed, 'downloaded': file in downloaded, 'api_key': meta.get('api_key'),
                 # What New screen asks before it starts one over (firmware/reached.py): None when nobody knows.
                 'reached': reached.of(file) if reached else None, 'override': bool(override and override(file))}
                for file, meta in profiles.items()
                if meta.get('screen') and meta.get('node') not in nodes and (meta.get('friendly') or None) not in devices]
