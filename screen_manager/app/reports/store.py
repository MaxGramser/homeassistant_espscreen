"""Every report of this app, and the one that is being made. tests/test_reports.py"""
import asyncio
import contextlib
from datetime import datetime, timezone
import json
import logging
from pathlib import Path
import re
import secrets
import time
import zipfile

import atomic
import feedback
from i18n import t
from reports.collection import Collection
from reports.crash_watch import CrashWatch
from reports.crashes import CrashStore, Decoder
from reports.facts import Facts
from reports.logs import LogBuffer, Logs
from reports.sending import Sending

LOG = logging.getLogger('screen_manager')

PRIVACY_URL = feedback.PRIVACY_URL
DEPTHS = ('basic', 'full')
KEEP = 5                     # reports kept on disk per app, oldest removed first


def new_id(clock=time.time):
    return f'r-{datetime.fromtimestamp(clock(), timezone.utc):%Y%m%d-%H%M%S}-{secrets.token_hex(3)}'


class Report:
    def __init__(self, id, inbox, depth, clock=time.time):
        self.id, self.inbox, self.depth = id, inbox, depth
        self.state, self.step, self.progress = 'collecting', 'identity', 0.0
        self.files, self.summary, self.warnings = [], {}, []
        self.texts = {}          # name -> text, in order of the zip
        self.size, self.reference, self.sent_at, self.expires_at, self.error = 0, None, None, None, None
        self.created = clock()
        self.path = None
        self.task = None

    def view(self):
        return {'id': self.id, 'screen': self.inbox, 'depth': self.depth, 'state': self.state, 'step': self.step,
                'progress': round(self.progress, 2), 'files': self.files, 'summary': self.summary, 'warnings': self.warnings,
                'size': self.size, 'reference': self.reference, 'sent_at': self.sent_at, 'expires_at': self.expires_at,
                'error': self.error}


class Reports(Facts, Logs, Sending, CrashWatch):
    """The reports of this app: made, kept on disk, shown and sent."""

    def __init__(self, manager, data, clock=time.time, transport=None):
        self.manager, self.data, self.clock = manager, Path(data), clock
        self.dir = self.data / 'reports'
        self.reports = {}
        self.crashes = CrashStore(self.data / 'crashes.json')
        self.decoder = Decoder(self.data)
        self.buffer = LogBuffer()
        self.transport = transport or self._post
        self.settings_path = self.dir / 'settings.json'
        self.settings = self._read_settings()
        self.index_path = self.dir / 'index.json'
        self.watch_task = None
        self._session = None
        logging.getLogger().addHandler(self.buffer)
        self._load_index()

    # ----- On disk, so a reference survives a restart of the app

    def _load_index(self):
        try:
            rows = json.loads(self.index_path.read_text())
        except (OSError, ValueError):
            return
        for row in rows if isinstance(rows, list) else []:
            if not isinstance(row, dict) or row.get('state') not in ('ready', 'sent'):
                continue
            path = self.dir / f"{row.get('id')}.zip"
            if not path.is_file():
                continue
            report = Report(row['id'], row.get('screen'), row.get('depth', 'basic'), self.clock)
            report.created = row.get('created') or report.created
            report.state, report.step, report.progress = row['state'], 'zip', 1.0
            report.files, report.summary, report.warnings = row.get('files') or [], row.get('summary') or {}, row.get('warnings') or []
            report.size, report.reference = row.get('size') or path.stat().st_size, row.get('reference')
            report.sent_at, report.expires_at, report.path = row.get('sent_at'), row.get('expires_at'), path
            try:
                with zipfile.ZipFile(path) as bundle:
                    report.texts = {name: bundle.read(name).decode('utf-8', 'replace') for name in bundle.namelist()}
            except (OSError, zipfile.BadZipFile):
                continue
            self.reports[report.id] = report

    def _save_index(self):
        rows = [{'id': r.id, 'screen': r.inbox, 'depth': r.depth, 'state': r.state, 'created': r.created, 'files': r.files,
                 'summary': r.summary, 'warnings': r.warnings, 'size': r.size, 'reference': r.reference, 'sent_at': r.sent_at,
                 'expires_at': r.expires_at} for r in self.reports.values() if r.state in ('ready', 'sent')]
        with contextlib.suppress(OSError):
            self.dir.mkdir(parents=True, exist_ok=True)
            atomic.write_json(self.index_path, rows)

    # ----- Settings: the remembered e-mail address

    def _read_settings(self):
        try:
            data = json.loads(self.settings_path.read_text())
            return data if isinstance(data, dict) else {}
        except (OSError, ValueError):
            return {}

    def remember(self, **values):
        self.settings.update(values)
        with contextlib.suppress(OSError):
            self.dir.mkdir(parents=True, exist_ok=True)
            atomic.write_json(self.settings_path, self.settings)

    # ----- The page

    def status(self, inbox, screen):
        profile, _ = self.manager.updates.resolve(screen)
        blockers = []
        if profile is None:
            blockers.append('no_profile')
        if any(r.inbox == inbox and r.state == 'collecting' for r in self.reports.values()):
            blockers.append('collecting')
        last = next((r for r in sorted(self.reports.values(), key=lambda r: r.created, reverse=True)
                     if r.inbox == inbox and r.state == 'sent'), None)
        return {'ready': not blockers, 'blockers': blockers, 'retention_days': self.settings.get('retention_days', 30),
                'last': {'id': last.id, 'reference': last.reference, 'sent_at': last.sent_at, 'depth': last.depth} if last else None,
                'crash': self.crashes.last(inbox, self.clock), 'email': self.settings.get('email'), 'privacy_url': PRIVACY_URL}

    def start(self, inbox, screen, depth):
        if depth not in DEPTHS:
            raise ValueError(t('addon.errors.report.depth'))
        status = self.status(inbox, screen)
        if 'collecting' in status['blockers']:
            raise ValueError(t('addon.errors.report.busy'))
        if 'no_profile' in status['blockers']:
            raise ValueError(t('addon.errors.report.no_profile'))
        # One unsent report per screen: a new one takes the place of the last that was never sent.
        for old in [r for r in self.reports.values() if r.inbox == inbox and r.state != 'sent']:
            self.delete(old.id)
        report = Report(new_id(self.clock), inbox, depth, self.clock)
        self.reports[report.id] = report
        report.task = asyncio.ensure_future(self._collect(report, screen))
        return report.id

    def get(self, id):
        report = self.reports.get(id)
        if report is None:
            raise ValueError(t('addon.errors.report.not_found'))
        return report

    def file(self, id, name):
        report = self.get(id)
        if name not in report.texts:
            raise ValueError(t('addon.errors.report.not_found'))
        return report.texts[name]

    def zip_bytes(self, id):
        report = self.get(id)
        if report.state == 'collecting' or report.path is None:
            raise ValueError(t('addon.errors.report.not_ready'))
        return report.path.read_bytes()

    def filename(self, id):
        report = self.get(id)
        stamp = datetime.fromtimestamp(report.created, timezone.utc).strftime('%Y%m%d-%H%M')
        node = re.sub(r'[^a-z0-9-]+', '-', str(report.summary.get('node') or report.inbox).lower()).strip('-')[:40]
        return f'tessera-report-{node}-{stamp}.zip'

    def delete(self, id):
        report = self.reports.pop(id, None)
        if report is None:
            return
        if report.task and not report.task.done():
            report.task.cancel()
        if report.path:
            with contextlib.suppress(OSError):
                report.path.unlink()
        self._save_index()

    def _prune(self):
        kept = sorted(self.reports.values(), key=lambda r: r.created, reverse=True)
        for old in kept[KEEP:]:
            self.delete(old.id)

    async def _collect(self, report, screen):
        try:
            await Collection(self, report, screen).run()
            self._prune()
            self._save_index()
            report.state = 'ready'
        except asyncio.CancelledError:
            raise
        except Exception as error:  # noqa: BLE001 - the page gets the sentence, the log the cause
            LOG.exception('Collecting the report of %s failed', report.inbox)
            report.state, report.error = 'failed', t('addon.errors.report.failed', reason=type(error).__name__)
        finally:
            report.progress = 1.0
            self.manager.notify()

    async def close(self):
        if self.watch_task:
            self.watch_task.cancel()
        for report in list(self.reports.values()):
            if report.task and not report.task.done():
                report.task.cancel()
