"""Offline hints survive restart, but never authorize a transport session."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import AsyncMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager/app'))
from page_capabilities import CapabilityCache
from page_delivery import Sender


class CapabilityCacheTests(unittest.TestCase):
    def test_restart_offline_then_replacement_and_downgrade(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'capabilities.json'
            screen = dict(device_id='test-device', firmware_known='0.3.1', node='test', board='guition',
                          shape={'width': 480, 'height': 480, 'dpi': 170, 'look': 'standard', 'columns': 2, 'rows': 3})
            sender = Sender(AsyncMock())
            sender.protocol, sender.tile_sizes = 2, {'single', 'square'}
            cache = CapabilityCache(path)
            cache.remember('text.test', screen, sender)
            cached = path.read_bytes()
            with patch.object(cache, '_save') as save:
                cache.remember('text.test', screen, sender)
                save.assert_not_called()
            restarted = CapabilityCache(path)
            offline = Sender(AsyncMock())
            restarted.restore('text.test', {'device_id': 'test-device', 'firmware_known': '0.3.1'}, offline)
            self.assertEqual(offline.last_protocol, 2)
            self.assertEqual(offline.last_tile_sizes, {'single', 'square'})
            self.assertIsNone(offline.protocol)
            self.assertIsNone(offline.session)
            self.assertIsNone(offline.confirmed)
            other_glass = {'width': 800, 'height': 480, 'dpi': 217, 'look': 'standard', 'columns': 3, 'rows': 3}
            for replacement in ({'device_id': 'other'}, {'firmware_known': '0.2.133'}, {'shape': other_glass}, {'node': 'other'}):
                unknown = Sender(AsyncMock())
                restarted.restore('text.test', {**screen, **replacement}, unknown)
                self.assertIsNone(unknown.last_protocol)
            # Another grid on the same glass is the same screen (firmware 0.53.0+: ESP Screens gives it one while it runs).
            regridded = Sender(AsyncMock())
            restarted.restore('text.test', {**screen, 'shape': {**screen['shape'], 'columns': 2, 'rows': 4}}, regridded)
            self.assertEqual(regridded.last_protocol, 2)
            self.assertEqual(path.read_bytes(), cached)
            sender.protocol, sender.tile_sizes = 1, {'single', 'wide', 'full'}
            restarted.remember('text.test', screen, sender)
            downgraded = Sender(AsyncMock())
            CapabilityCache(path).restore('text.test', screen, downgraded)
            self.assertEqual(downgraded.last_protocol, 1)
            self.assertNotIn('square', downgraded.last_tile_sizes)
            restarted.forget('text.test')
            self.assertEqual(CapabilityCache(path).records, {})

    def test_the_device_name_a_screen_said_is_kept_for_that_device_alone(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'capabilities.json'
            sender = Sender(AsyncMock())
            sender.protocol = 2
            CapabilityCache(path).remember('text.test', {'device_id': 'd1', 'node': 'office-1'}, sender)
            cache = CapabilityCache(path)
            self.assertEqual(cache.node('text.test', {'device_id': 'd1', 'node': None}), 'office-1')
            for inbox, screen in (('text.test', {'device_id': 'd2'}), ('text.test', {}), ('text.other', {'device_id': 'd1'})):
                self.assertIsNone(cache.node(inbox, screen))
            # A file somebody edited, or one from before the name was kept, says nothing.
            for record in (None, {}, {'identity': None}, {'identity': {'device_id': 'd1'}}, {'identity': {'device_id': 'd1', 'node': 5}}):
                cache.records['text.test'] = record
                self.assertIsNone(cache.node('text.test', {'device_id': 'd1'}))

    def test_the_grids_a_screen_said_are_kept_for_editing_offline(self):
        # Firmware 0.53.0+: the grids a screen takes, so a grid can be chosen while it is offline.
        grids = {'upright': False, 'landscape': {'columns': 2, 'rows': 3, 'min': [1, 1], 'max': [3, 5]},
                 'portrait': {'columns': 2, 'rows': 3, 'min': [1, 1], 'max': [3, 5]}}
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'capabilities.json'
            screen = dict(device_id='test-device', firmware_known='0.53.0', node='test', board='guition')
            sender = Sender(AsyncMock())
            sender.protocol, sender.tile_sizes, sender.grids = 2, {'single'}, grids
            CapabilityCache(path).remember('text.test', screen, sender)
            offline = Sender(AsyncMock())
            CapabilityCache(path).restore('text.test', screen, offline)
            self.assertEqual(offline.last_grids, grids)
            self.assertIsNone(offline.grids)
            # A record with broken grids restores none.
            data = json.loads(path.read_text())
            data['screens']['text.test']['grids'] = {'upright': False}
            path.write_text(json.dumps(data))
            broken = Sender(AsyncMock())
            CapabilityCache(path).restore('text.test', screen, broken)
            self.assertIsNone(broken.last_grids)

    def test_an_offline_screen_keeps_the_features_of_its_last_hello(self):
        # GitHub #452: a screen that went away had no features, so a save with a template tile asked for firmware 0.58.0
        # it had long had. Its last hello's features stand while it is away, also after a restart of the app.
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'capabilities.json'
            screen = dict(device_id='test-device', firmware_known='0.62.0', node='test', board='guition')
            sender = Sender(AsyncMock())
            sender.protocol, sender.tile_sizes = 2, {'single'}
            sender.features = sender.last_features = {'text_card', 'todo_card'}
            self.assertEqual(sender.known_features(), {'text_card', 'todo_card'})
            CapabilityCache(path).remember('text.test', screen, sender)
            sender.disconnected()
            self.assertEqual(sender.features, set())
            self.assertEqual(sender.known_features(), {'text_card', 'todo_card'}, 'away: the last hello stands')
            offline = Sender(AsyncMock())
            self.assertIsNone(offline.known_features(), 'never heard: nothing is held against a layout')
            CapabilityCache(path).restore('text.test', screen, offline)
            self.assertEqual(offline.known_features(), {'text_card', 'todo_card'})

    def test_untrusted_or_missing_cache_only_restricts_editor(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'capabilities.json'
            for contents in ('broken', 'null', '[]', '{"version":99,"screens":{}}',
                             json.dumps({'version': 1, 'screens': {'text.test': {'identity': {'device_id': 'test'}, 'protocol': 2, 'sizes': [None]}}})):
                path.write_text(contents)
                sender = Sender(AsyncMock())
                CapabilityCache(path).restore('text.test', {'device_id': 'test'}, sender)
                self.assertIsNone(sender.last_protocol)


class OfflineSaves(unittest.TestCase):
    def test_a_template_tile_for_an_offline_screen_needs_no_firmware_it_has(self):
        try:
            from manager import Manager
        except ImportError:
            self.skipTest('Run using .venv-portal/bin/python for server tests')
        from types import SimpleNamespace
        import text_tile
        sender = Sender(AsyncMock())
        sender.protocol, sender.features, sender.last_features = 2, {'text_card'}, {'text_card'}
        running = [(0, 62, 0)]
        manager = SimpleNamespace(page_senders={'text.test': sender}, firmware_version=lambda inbox, screen=None: running[0])
        manager._modules_asked = lambda inbox, layout: Manager._modules_asked(manager, inbox, layout)
        layout = {'tiles': [{'entity': text_tile.TEXT_TILE, 'name': 'Note', 'options': {'template': 'hi'}}]}
        self.assertIsNone(Manager.needs_firmware(manager, 'text.test', layout))
        self.assertIsNone(Manager.missing_module(manager, 'text.test', layout))
        sender.disconnected()
        self.assertIsNone(Manager.needs_firmware(manager, 'text.test', layout), 'away, it still draws template tiles')
        sender.last_features = set()
        # GitHub #538: a screen on a new firmware that says it cannot has a build without the module (a 4 MB screen,
        # the lite tier): no firmware helps it, so it is told what the tile needs, not to install one it already runs.
        self.assertIsNone(Manager.needs_firmware(manager, 'text.test', layout), 'a new firmware without the module')
        self.assertEqual(Manager.missing_module(manager, 'text.test', layout), 'text')
        running[0] = (0, 57, 0)
        self.assertEqual(Manager.needs_firmware(manager, 'text.test', layout), text_tile.FIRMWARE, 'a firmware from before the tile')
        self.assertIsNone(Manager.missing_module(manager, 'text.test', layout))

    def test_every_tile_of_a_module_names_what_it_needs_in_every_language(self):
        # GitHub #538: each kind missing_module returns has its message, in every language the app speaks.
        root = Path(__file__).resolve().parent.parent / 'screen_manager' / 'translations'
        for path in root.glob('*.json'):
            if path.name == 'en-GB.json':
                continue
            texts = json.loads(path.read_text(encoding='utf-8'))
            for kind in ('text', 'todo', 'call'):
                self.assertTrue(texts['addon']['errors']['layout'].get(f'{kind}_not_built'), f'{path.name}: {kind}_not_built')
            self.assertTrue(texts['addon']['status'].get('not_built'), f'{path.name}: status.not_built')

