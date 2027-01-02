"""Plugins in the app (docs/PLUGINS.md): which exist, which each screen runs, the file that builds them into a screen's
firmware, and the data their tiles show.

Where plugins come from:
- **the index**, github.com/MaxGramser/tessera-plugins `index.json`: every plugin with its manifest, its texts and its
  README at the commit of its release. Read when the editor opens and at most every ten minutes, kept in
  /data/plugins/ for when the internet is away.
- **a folder** in Home Assistant's config, `tessera-plugins/<id>/` beside the `esphome/` folder: a plugin someone is
  making. Every build takes what the folder holds now; the app shows it as a test and offers no updates.

The app itself runs no plugin code: it reads the manifest (plugin_manifest.py), writes the screen's plugins file so
ESPHome builds the plugin into that screen, and carries out the plugin's fetches with its own rules (plugin_fetch.py).
ESPHome does run a plugin's Python, its component's `__init__.py`, while it builds the screen, in this app's container
(docs/PLUGINS.md, "Where a plugin's code runs"): the build gets the environment the build tools read and nothing of the
app's own (firmware.build_environment), and the plugins repository holds a listed plugin's Python to what a component
needs (its tools/check.py).

Every subject is a trait of its own beside this file; what they share is set up here.
"""
import time
from pathlib import Path

import plugin_fetch
import plugin_likes
import plugin_pictures
from plugin_store import PluginSecrets, PluginStore
from plugins.answers import Answers
from plugins.building import Building
from plugins.changes import Changes
from plugins.data import Data
from plugins.drawing import Drawing
from plugins.files import Files
from plugins.fitting import Fitting
from plugins.known import record_origin
from plugins.likes import Likes
from plugins.previews import Previews
from plugins.settings import Settings
from plugins.shelf import Shelf
from plugins.shots import Shots
from plugins.store_page import StorePage


class Plugins(Shelf, Likes, Shots, StorePage, Previews, Drawing, Fitting, Changes, Building, Files, Data, Settings, Answers):
    def __init__(self, manager, data_dir, config_dir, session_factory=None):
        self.manager = manager
        # When this app started: a plugin build the app restarted during is started once more (settle) as soon as its
        # screen has an address again, and only failed when it still has none this long after the start.
        self.started_at = time.time()
        self._waited = set()   # (inbox, plugin, version) built again once after its screen came back (_after_offline)
        # The app's loops of this service, listed by Manager.loops and started by server.py: counting its plugins in the store, and settling
        # what a restart or an absent screen left (resume_after_start).
        self.counting_task = self.resume_task = None
        self.data = Path(data_dir) / 'plugins'
        self.config = Path(config_dir)
        self.store = PluginStore(Path(data_dir) / 'plugins.json')
        self.secrets = PluginSecrets(Path(data_dir) / 'plugin_secrets.json')
        installed = {}
        for records in self.store.everywhere().values():
            for record in records:
                installed.setdefault(record['id'], set()).add(record_origin(record))
        self.secrets.adopt(installed)
        self.liker = plugin_likes.Likes(Path(data_dir) / 'plugin_likes.json')
        self.fetcher = plugin_fetch.Fetcher(session_factory=session_factory)
        # The pictures of plugin tiles (plugin API 0.10), through the fetcher's session, or Home Assistant's own.
        self.pictures = plugin_pictures.Pictures(self.fetcher, lambda path: self.manager.ha.entity_picture(path))
        self.index = {}             # id -> Entry, from index.json
        self.index_state = {'at': None, 'error': None, 'etag': None, 'branch': None, 'checked': 0.0, 'blocked': [],
                            'featured': []}
        # likes.json: how many like each plugin; `fresh`: the website's own answer to a like from this app, which counts
        # until likes.json has caught up (it is copied once an hour).
        self.likes = {'counts': {}, 'etag': None, 'checked': 0.0, 'fresh': {}}
        # stats.json: per plugin its likes, rating, ratings and homes; `fresh` as for likes, from this app's own rating.
        self.stats = {'numbers': {}, 'etag': None, 'fresh': {}}
        # The store's pictures the plugins repository published (plugins/shots.py): (id, version) -> its cover and screens.
        self.shots = {'files': {}, 'etag': None, 'checked': 0.0}
        self.pictures_rest = 0.0    # until when no picture is asked for (shelf.py read_bytes)
        self.folders = {}           # id -> Entry, from tessera-plugins/<id>/
        self.folder_errors = {}     # folder name -> what is wrong with it
        self.snapshots = {}         # (id, ref) -> Entry of an installed release
        self.links = {}             # id -> Entry added with a link (a release of any repository, or a branch to test)
        self.links_checked = 0.0    # when refresh_links last asked for the linked repositories' newest releases
        self.saver_cache = {}       # (inbox, key) -> the fetch's answer for a plugin's step of the screensaver (0.14)
        self.fetch_asks = {}        # (inbox, plugin) -> the moments of its fetches the screen asked for (0.27), a minute
        self.http = None            # the session that reads the index: never the one that holds Home Assistant's token
        # A plugin's own code for the editor's preview (plugin_module.py): what the plugins repository publishes for the
        # preview of one number ((id, version) -> {sha256, bytes}), and what each module file on disk came to when it
        # was checked ((path, time, size) -> why not, or None), so a file is read and checked once, not at every ask.
        self.published = {'abi': None, 'modules': {}, 'etag': None, 'checked': 0.0}
        self.module_checks = {}
        self.module_reads = {}
        # Drawing a plugin on this machine (plugins/drawing.py): what each folder's files came to ((their times) -> a word),
        # why a drawing did not come ((id, what it is made of, preview) -> what the editor says), and the kit's own number.
        self.folder_keys, self.undrawn, self.kit_abi = {}, {}, None
        # A plugin's preview.yaml as read ((id, ref or the file's time) -> its mapping, or None for a plugin without one).
        self.example_specs = {}
        self.ready = False
        self._load_cached_index()
        self.scan_folders()
        self.ready = True
