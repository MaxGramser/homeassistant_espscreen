"""The firmware of the screens: their YAML in the ESPHome folder, and the ESPHome jobs that build and send it.

YAML and secrets stay local; no shell and no arbitrary commands. Every subject is a trait of its own beside this file:

- profiles.py: which screens there are, making and removing one; profile_yaml.py reads their YAML and changes a line of it;
- edits.py: what the app changes in that YAML before it builds; sidecars.py: the Override YAML and the plugins beside it;
- wifi.py and secrets_yaml.py: the Wi-Fi and ESPHome's secrets.yaml;
- boards.py: the boards New screen offers;
- jobs.py: one job, from its check to its end; environment.py: what a build gets of this container;
- reached.py: how far a profile's firmware came towards its screen;
- images.py: what a build leaves; bridge.py: the step to a wide partition table.

What they share is set up here.
"""
import glob
from pathlib import Path
import shutil

import build_logs
import prebuilt
from core import SHAPES
from firmware.boards import BOARD_CHOICES, offered
from firmware.bridge import Bridge
from firmware.edits import Edits
from firmware.environment import Environment, build_environment, idf_constraints
from firmware.images import Images
from firmware.jobs import Jobs
from firmware.profile_yaml import LenientLoader, profile_meta
from firmware.profiles import Profiles
from firmware.reached import Reached
from firmware.secrets_yaml import read_secrets
from firmware.sidecars import Sidecars
from firmware.wifi import Wifi

__all__ = ['BOARD_CHOICES', 'Firmware', 'LenientLoader', 'build_environment', 'idf_constraints', 'offered', 'profile_meta', 'read_secrets']


class Firmware(Profiles, Wifi, Sidecars, Edits, Bridge, Images, Environment, Jobs):
    OVERRIDE_SUFFIX = '.local.yaml'
    OVERRIDE_LIMIT = 12 * 1024  # bytes; checked here, far below the request body limit (128 KB since app 0.2.78)
    # No screen has a dot in its name, so no profile is hidden behind these.
    BRIDGE_SUFFIX = '.bridge.yaml'
    # The plugins of a screen (docs/PLUGINS.md): one file only this app writes, beside its YAML and attached once under
    # `packages:` as `tessera_plugins: !include <name>.plugins.yaml`, the way Override YAML is attached. ESPHome Device
    # Builder, another computer that shares the folder, and this app's own updates all build the same plugins from it.
    PLUGINS_SUFFIX = '.plugins.yaml'
    PLUGINS_LIMIT = 16 * 1024
    # The board of a screen on a board someone added (docs/OWN_BOARDS.md), which only this app writes.
    BOARD_SUFFIX = '.board.yaml'
    # Where Linux says how much memory is free, read before a build (build_memory, app 0.4.65); a test points elsewhere.
    MEMINFO = '/proc/meminfo'
    # And where a container's own memory limit is kept, which /proc/meminfo leaves out (build_memory.available_mb).
    CGROUP = '/sys/fs/cgroup'

    def __init__(self, root, data):
        self.root, self.data = Path(root).resolve(), Path(data)
        self.job = None
        self.task = None
        self.logs = build_logs.Tee(300)  # also written to disk while a build runs (build_logs.py)
        self.process = None
        # How far each profile's firmware came towards its screen, also over a restart: `installed` and `downloaded` below.
        self.reached = Reached(self.data / 'firmware-reached.json', lambda file: (self.root / file).is_file())
        # Factory image per profile from its last successful build in this process; only these are downloaded,
        # so a download is never older than the profile's latest build.
        self.images = {}
        # Images built to be fetched from the page (Download, the browser flasher) that it has not fetched yet: the
        # automatic clean-up keeps their build folders (build_files.py, GitHub #591).
        self.unfetched = set()
        self._names = {}  # file -> (stat signature, meta or None); parsed only when the file changes
        self._listed = None  # (the folder and its time, the profiles in it): profiles()
        self.language = None  # the language builds speak: the manager's Settings -> Language & region (app 0.2.90)
        # What the app knows of a profile's chip without a cable (chip_revision.known): the manager's, from the screen's
        # "Screen chip" sensor or its Override YAML. A callable of the profile's file name; None on its own (a test).
        self.chip_of = None
        # Where a profile's screen is on the network now (Manager.address_of_profile); None on its own (a test).
        self.address_of = None
        # The app's build line (build_queue.BuildQueue), which alone starts a job here; None on its own (a test).
        self.builds = None
        # The build server builds go to first when it is on (build_server.BuildServer, docs/BUILDS.md "On a build
        # server"), and per profile the images of its last build there: what `esphome upload --file` sends.
        self.server = None
        self.served = {}
        self.fresh = set()   # profiles whose next build starts from an empty build folder, on the server too
        # The firmware GitHub made ahead (docs/PREBUILT.md), and the new screens a person chose it for, each with its
        # edition (None: the standard one): until one is on, a try again takes it again, unless they ask for a build of
        # their own.
        self.prebuilt = prebuilt.Prebuilt()
        self.quick = {}
        # The board file of a board someone added, by its key (own_boards.OwnBoards.screen_file).
        self.own_board = None

    @property
    def installed(self):
        """The profiles whose firmware was seen going on; the page nudges pairing for them."""
        return self.reached.at('installed')

    @property
    def downloaded(self):
        """The profiles whose image was fetched and not seen going on; they get their own pairing nudge."""
        return self.reached.at('downloaded')

    def ports(self):
        return sorted(set(glob.glob('/dev/serial/by-id/*') or glob.glob('/dev/ttyUSB*') + glob.glob('/dev/ttyACM*')))

    def status(self):
        # A profile of one of this project's boards also names the chip it is built for (boards.json), which the
        # browser flasher under Firmware & USB compares with the chip on the cable before it builds anything.
        # And the board itself, which New screen draws when an installation is taken up again.
        shapes = {file: SHAPES.get(meta.get('package') or '', {}) for file, meta in self.profile_names().items()}
        profiles = [{**entry, **{key: shapes[entry['file']][key] for key in ('chip', 'board') if shapes.get(entry['file'], {}).get(key)}}
                    for entry in self.profiles()]
        return {'available': bool(shutil.which('esphome')), 'profiles': profiles,
                'ports': self.ports(), 'job': self.job, 'logs': list(self.logs), 'wifi': self.wifi_status(),
                'downloads': sorted(self.images), 'boards': offered()}
