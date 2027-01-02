"""One report being made: every step the page shows, the files it leaves and the summary over them (docs/REPORTS.md).
tests/test_reports.py"""
import collections
import contextlib
import io
import json
import logging
import os
from pathlib import Path
import zipfile

import build_cache
import core
import redaction
from reports import live_log
from reports.crashes import crash_summary, now_iso
from reports.facts import heard, SENSORS

LOG = logging.getLogger('screen_manager')


def as_json(value):
    return json.dumps(value, indent=1, ensure_ascii=False, default=str)


class Collection:
    """`texts` holds the files in their order, `report.summary` what summary.json and the head of report.md say, and
    `report.warnings` what could not be read: a report is made with what is there."""

    def __init__(self, reports, report, screen):
        self.reports, self.manager = reports, reports.manager
        self.report, self.screen, self.inbox = report, screen, report.inbox
        self.warnings, self.full = report.warnings, report.depth == 'full'
        self.texts = {}

    async def run(self):
        self.entry = await self.reports.entry_of(self.screen)
        self.names = self.names_of_screen()
        self.step('identity', 0.05)
        await self.identity()
        self.step('profile', 0.15)
        self.profile_files()
        self.step('crash', 0.2)
        await self.screen_itself()
        self.step('ha_log', 0.7)
        await self.home_assistant()
        self.step('addon_log', 0.85)
        await self.own_log()
        self.step('build_log', 0.9)
        self.keep('build.log', self.reports.build_log(self.profile))
        self.step('zip', 0.95)
        self.pack()

    def step(self, name, progress):
        self.report.step, self.report.progress = name, progress
        self.manager.notify()

    # ----- What leaves is redacted

    def names_of_screen(self):
        meta, mac = self.manager.built_as(self.screen), self.reports.mac_of(self.screen)
        names = [*(self.screen.get(key) for key in ('name', 'device', 'node')), meta.get('node'), meta.get('friendly'),
                 self.screen.get('ip'), (self.entry or {}).get('title'), mac, mac.replace(':', '') if mac else None]
        return [name for name in names if isinstance(name, str) and name.strip()]

    @property
    def secret_values(self):
        return [*(getattr(self.manager.firmware, '_secret_values', None) or ()), *filter(None, [self.manager.screen_key(self.screen)])]

    def keep(self, name, text):
        if text:
            self.texts[name] = redaction.redact_text(text, self.names, self.secret_values)

    # ----- The steps

    async def identity(self):
        manager, screen, reports = self.manager, self.screen, self.reports
        self.profile, self.host = manager.updates.resolve(screen)
        self.stem = Path(self.profile).stem if self.profile else None
        board = manager.feedback_board(screen) or screen.get('board')
        catalog = (reports.board_row(board) or {}).get('catalog') or {}
        self.chip = reports.chip_of(board)
        self.layout = manager.layouts.get(self.inbox, {})
        tiles = self.layout.get('tiles') or []
        self.elf = reports.decoder.elf(self.stem) if self.stem else None
        versions, info = manager.feedback_versions(screen), await reports.supervisor_info()
        running = self.running_plugins()
        self.summary = self.report.summary = {
            'board': board, 'board_name': ' '.join(str(catalog.get(k)) for k in ('name', 'model') if catalog.get(k)) or None,
            'board_status': catalog.get('status'), 'inch': catalog.get('inch'),
            'chip': self.chip, 'shape': screen.get('shape'), 'features': screen.get('features'), 'flash': screen.get('flash'),
            'firmware': versions.get('firmware_version'), 'firmware_raw': screen.get('firmware'),
            'channel': core.channel(), 'ref': reports.ref_of(self.profile),
            'esphome': build_cache.esphome_version(), 'addon': versions.get('addon_version') or core.app_version(),
            'ha': info.get('homeassistant'), 'supervisor': info.get('supervisor'), 'os': info.get('hassos'),
            'machine': info.get('machine'), 'arch': info.get('arch'),
            'plugins': running, 'plugins_source': 'hello' if running else None,
            'crash': None, 'online': bool(screen.get('online')), 'built_on': self.built_on(), 'elf': self.elf is not None,
            'node': screen.get('node') or manager.built_as(screen).get('node'), 'language': screen.get('language'),
            'area_set': bool(screen.get('area')), 'status': screen.get('status'), 'memory': self.memory(),
            'pages': how_many(self.layout.get('pages')), 'tiles': len(tiles), 'cards': card_kinds(tiles),
            'profile': self.profile, 'depth': self.report.depth, 'made_at': now_iso(reports.clock),
            'plugins_installed': reports.installed_plugins(self.inbox),
        }
        self.sensors = reports.device_sensors(screen)
        if self.sensors:
            self.summary['sensors'] = self.sensors
        if not screen.get('online'):
            self.warnings.append('screen_offline')

    def built_on(self):
        if self.elf is not None:
            return 'build_server' if self.elf.is_relative_to(self.reports.data / 'build' / self.stem / 'server') else 'addon'
        if self.stem and (self.reports.data / 'build' / self.stem / 'server').exists():
            return 'build_server'
        return 'unknown'

    def memory(self):
        sender = self.manager.page_senders.get(self.inbox)
        return (sender.memory or sender.last_memory) if sender else None

    def running_plugins(self):
        return plugin_summary(self.manager.plugins.running().get(self.inbox, []))

    def profile_files(self):
        firmware = self.manager.firmware
        if self.profile:
            for name, file in (('profile.yaml', self.profile), ('override.yaml', self.stem + firmware.OVERRIDE_SUFFIX),
                               ('plugins.yaml', self.stem + firmware.PLUGINS_SUFFIX),
                               ('board.yaml', self.stem + firmware.BOARD_SUFFIX)):
                with contextlib.suppress(OSError):
                    self.keep(name, (firmware.root / file).read_text())
        else:
            self.warnings.append('no_profile')
        if self.full:
            self.keep('layout.json', as_json(self.layout))

    async def screen_itself(self):
        """The live log of the screen, with the crash it kept from its previous boot."""
        lines, device, readings = await self.read_screen()
        # What Home Assistant does not keep of the screen's sensors (off there, or not heard yet), the screen said itself.
        said = {name: readings[name] for name in SENSORS if name in readings and not heard(self.sensors.get(name))}
        if said:
            self.summary['sensors'] = {**self.sensors, **said}
        await self.read_crash(lines)
        kept = self.reports.crashes.record(self.inbox).get('crashes') or []
        self.summary['crash'] = {'reason': kept[-1]['reason'], 'at': kept[-1]['at'],
                                 'decoded': kept[-1].get('decoded') or []} if kept else None
        self.summary['device'] = live_log.device_info_dict(device)
        self.keep('screen.log', '\n'.join([
            *crash_text(kept),
            f'# Live log, {live_log.CAPTURE_SECONDS} s at DEBUG (the firmware caps it at its compiled level)' if lines
            else '# Live log: none (the screen was offline or could not be reached)', *lines]))
        self.plugins_again()

    async def read_screen(self):
        """(lines, device_info or None, what its sensors say now)."""
        key, readings = self.reports.api_key(self.profile) if self.profile else None, {}
        if self.profile and key is None and self.reports.needs_key(self.profile):
            self.warnings.append('no_api_key')
        if self.screen.get('online') and self.host:
            self.step('screen_log', 0.25)
            try:
                return *await live_log.screen_log(self.host, key, live_log.CAPTURE_SECONDS, name=self.inbox, debug=True,
                                                  readings=readings), readings
            except Exception as error:  # noqa: BLE001 - the report says the log could not be read
                LOG.info('Reading the log of %s failed (%s)', self.inbox, type(error).__name__)
                self.warnings.append('screen_log_failed')
        return [], None, readings

    async def read_crash(self, lines):
        crash = crash_summary(lines, self.reports.clock) if lines else None
        why = None
        if crash:
            crash['decoded'], why = await self.reports.decoder.decode(self.stem, self.chip, crash['lines'], crash.get('elf'))
            self.reports.crashes.add(self.inbox, crash)
        elif lines:
            self.warnings.append('no_crash_record')
        if why or (self.stem and self.elf is None):
            self.warnings.append(why or 'no_elf')

    def plugins_again(self):
        """The screen's hello names what it runs, and the app forgets it when the screen goes (page_delivery). A screen
        that was restarting as the report began, the one a report is made for, had said none: it is asked once more
        now, after the log's 45 seconds, and failing that the plugins the app installed on it stand in, said so
        (TR-4EFBDE, 2026-10-23: a Tab5 with nine plugins, "Plugins running: none")."""
        summary = self.summary
        if not summary['plugins']:
            summary['plugins'] = self.running_plugins()
            summary['plugins_source'] = 'hello' if summary['plugins'] else None
        if not summary['plugins'] and summary['plugins_installed']:
            summary['plugins'] = plugin_summary(summary['plugins_installed'])
            summary['plugins_source'] = 'installed'

    async def home_assistant(self):
        """Home Assistant's log and its diagnostics of the screen."""
        log = await self.reports.ha_log(self.names, self.full)
        if log is None:
            self.warnings.append('ha_log_unavailable')
        self.keep('home-assistant.log', log)
        diagnostics = await self.reports.diagnostics(self.screen, self.full, self.entry)
        if diagnostics is None:
            self.warnings.append('diagnostics_unavailable')
            return
        self.texts['diagnostics.json'] = as_json(redaction.redact_data(diagnostics, names=self.names, values=self.secret_values))
        self.summary['ha'] = self.summary.get('ha') or (diagnostics.get('home_assistant') or {}).get('version')

    async def own_log(self):
        own = await self.reports.addon_log()
        if own is None:
            self.warnings.append('addon_log_unavailable')
            own = '\n'.join(self.reports.buffer.lines)
        self.keep('addon.log', own)

    def pack(self):
        """report.md first, summary.json second, then the zip."""
        report, folder = self.report, self.reports.dir
        report.texts = {'report.md': report_md(self.summary, self.warnings, self.texts), 'summary.json': as_json(self.summary),
                        **self.texts}
        report.files = [{'name': name, 'size': len(text.encode('utf-8')), 'lines': text.count('\n') + 1,
                         'kind': name.rsplit('.', 1)[-1]} for name, text in report.texts.items()]
        folder.mkdir(parents=True, exist_ok=True)
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, 'w', zipfile.ZIP_DEFLATED) as bundle:
            for name, text in report.texts.items():
                bundle.writestr(name, text)
        report.path, report.size = folder / f'{report.id}.zip', len(buffer.getvalue())
        report.path.write_bytes(buffer.getvalue())
        with contextlib.suppress(OSError):
            os.chmod(report.path, 0o600)


def card_kinds(tiles):
    """What the tiles are, counted by kind: an entity's domain, a plugin's or a content tile's kind."""
    kinds = collections.Counter()
    for tile in tiles:
        if not isinstance(tile, dict):
            continue
        entity = tile.get('entity')
        content = tile.get('content') if isinstance(tile.get('content'), dict) else {}
        kind = entity.split('.', 1)[0] if isinstance(entity, str) and '.' in entity else content.get('kind') or ('plugin' if tile.get('key') else '?')
        kinds[str(kind)] += 1
    return dict(sorted(kinds.items()))


def how_many(value):
    """How many: a list's length, a number as it is (a layout keeps its page count as a number)."""
    if isinstance(value, (list, tuple, dict)):
        return len(value)
    return value if isinstance(value, int) else None


def crash_text(crashes):
    if not crashes:
        return []
    lines = ['# Crashes this app saw (newest last)']
    for crash in crashes:
        lines += [f"## {crash.get('at')}  {crash.get('reason')}", *(crash.get('lines') or [])]
        if crash.get('decoded'):
            lines += ['decoded:', *('  ' + line for line in crash['decoded'])]
        lines.append('')
    return lines


def plugin_summary(items):
    """Plugins as the summary lists them, id and version only: from a hello's list or the store's records."""
    return [{'id': p.get('id'), 'version': p.get('version')} for p in items or [] if isinstance(p, dict)]


def plugin_lines(s):
    """The two lines of report.md about plugins: what the app installed on the screen (the store, with a record's
    state when it is not active), and what the screen's own hello said it runs, or that none was heard and the
    installed ones stand in for it in the summary."""
    installed = ', '.join(f"{r.get('id')} {r.get('version')}" + (f" ({r['state']})" if r.get('state') not in (None, 'active') else '')
                          for r in s.get('plugins_installed') or [] if isinstance(r, dict)) or 'none'
    if s.get('plugins_source') == 'installed':
        running = 'not heard (the screen said no hello while the report was made; the installed ones stand in)'
    else:
        running = ', '.join('%s %s' % (p.get('id'), p.get('version')) for p in s.get('plugins') or []) or 'none'
    return [f'- Plugins installed: {installed}', f"- Plugins running (the screen's hello): {running}"]


def report_md(s, warnings, texts):
    crash = s.get('crash') or {}
    lines = [f"# Tessera troubleshooting report ({s.get('made_at')})", '',
             f"- Board: {s.get('board_name') or s.get('board')} (`{s.get('board')}`, {s.get('chip') or 'chip unknown'}), shape {s.get('shape')}",
             f"- Firmware: {s.get('firmware') or s.get('firmware_raw')} on {s.get('channel') or '?'} ({s.get('ref') or 'ref unknown'}), ESPHome {s.get('esphome')}, built on {s.get('built_on')}, ELF here: {s.get('elf')}",
             f"- App: {s.get('addon')}; Home Assistant {s.get('ha')}, Supervisor {s.get('supervisor')}, OS {s.get('os')}, {s.get('machine')} ({s.get('arch')})",
             f"- Screen: online {s.get('online')}, status {s.get('status')}, language {s.get('language')}, pages {s.get('pages')}, tiles {s.get('tiles')}, cards {', '.join(s.get('cards') or [])}",
             *plugin_lines(s),
             f"- Memory (hello): {s.get('memory')}", f"- Sensors: {s.get('sensors')}", f"- Device info: {s.get('device')}", '']
    if crash:
        lines += ['## Last crash', f"{crash.get('at')}: {crash.get('reason')}", *('  ' + d for d in crash.get('decoded') or []), '']
    else:
        lines += ['## Crashes', 'None seen by the app.', '']
    if warnings:
        lines += ['## Notes', *(f'- {w}' for w in warnings), '']
    lines += ['## Files', *(f'- {name}' for name in ['report.md', 'summary.json', *texts.keys()]), '',
              'Redacted: passwords, keys, Wi-Fi names, IP and MAC addresses, coordinates; the screen\'s names read `<screen>`.']
    return '\n'.join(lines)
