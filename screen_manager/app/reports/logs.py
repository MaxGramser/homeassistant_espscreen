"""The logs around a screen: Home Assistant's lines about it, this app's own and the last build's. tests/test_reports.py"""
import collections
import contextlib
from datetime import datetime, timezone
import logging
import os
import re

from aiohttp import ClientTimeout

from reports.live_log import strip_ansi

LOG = logging.getLogger('screen_manager')

HA_LOG_LINES = 2000
ADDON_LOG_LINES = 1500
# Home Assistant's own log line: time, level, thread, logger name, message. What has no such head continues the line
# before it (a traceback).
HA_LINE = re.compile(r'^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d+) (\w+) \(([^)]*)\) \[([^\]]+)\] (.*)$')
SCREEN_LOGGERS = ('homeassistant.components.esphome', 'aioesphomeapi', 'noiseprotocol', 'bleak_esphome')


def ha_log_lines(text, names, loggers=SCREEN_LOGGERS, everything=False, limit=HA_LOG_LINES):
    """The lines of Home Assistant's log about one screen: those of the ESPHome integration and its library that name
    the screen (its device name, friendly name, node, host or MAC), with their continuation lines; `everything` keeps
    every line of those loggers (depth full). The last `limit` lines."""
    wanted = tuple(n.lower() for n in names if isinstance(n, str) and len(n) >= 3)
    out, keeping = [], False
    for line in text.splitlines():
        head = HA_LINE.match(line)
        if head:
            logger, message = head.group(4), head.group(5)
            keeping = logger.startswith(loggers) and (everything or any(n in message.lower() for n in wanted))
        if keeping:
            out.append(line)
    return out[-limit:]


def system_log_text(entries, everything=False):
    """Home Assistant's kept warnings and errors (websocket system_log/list) as text, newest first as it gives them."""
    lines = []
    for entry in entries or []:
        if not isinstance(entry, dict):
            continue
        name = str(entry.get('name') or '')
        if not everything and not name.startswith(SCREEN_LOGGERS):
            continue
        when = datetime.fromtimestamp(float(entry.get('timestamp') or 0), timezone.utc).strftime('%Y-%m-%d %H:%M:%S')
        source = entry.get('source') or []
        lines.append(f"{when} {entry.get('level')} [{name}] x{entry.get('count', 1)} {':'.join(str(s) for s in source)}")
        for message in entry.get('message') or []:
            lines.append(f'  {message}')
        if entry.get('exception'):
            lines.extend('  ' + l for l in str(entry['exception']).splitlines())
    return '\n'.join(lines)


def entries_about(entries, names):
    """system_log entries with only the messages that name the screen (an entry groups every screen's lines)."""
    wanted = tuple(n.lower() for n in names if isinstance(n, str) and len(n) >= 3)
    out = []
    for entry in entries:
        if not isinstance(entry, dict):
            continue
        messages = [m for m in entry.get('message') or [] if any(w in str(m).lower() for w in wanted)]
        if messages or (not entry.get('message') and str(entry.get('name', '')).startswith(SCREEN_LOGGERS)):
            out.append({**entry, 'message': messages})
    return out


class LogBuffer(logging.Handler):
    """The app's own last lines, so the report has them even where the Supervisor's /addons/self/logs says no."""

    def __init__(self, size=ADDON_LOG_LINES):
        super().__init__()
        self.lines = collections.deque(maxlen=size)
        self.setFormatter(logging.Formatter('%(asctime)s %(levelname)s [%(name)s] %(message)s'))

    def emit(self, record):
        with contextlib.suppress(Exception):
            self.lines.append(self.format(record))


class Logs:
    """What Reports reads of the logs."""

    async def addon_log(self):
        token = os.environ.get('SUPERVISOR_TOKEN', '')
        session = getattr(self.manager.ha, 'session', None)
        if not token or session is None:
            return None
        try:
            async with session.get('http://supervisor/addons/self/logs', headers={'Authorization': f'Bearer {token}', 'Range': f'entries=:-{ADDON_LOG_LINES}:'},
                                   timeout=ClientTimeout(total=20)) as response:
                if response.status != 200:
                    LOG.info('The Supervisor gave no log of this app for the report (%s)', response.status)
                    return None
                text = await response.text()
                return '\n'.join(strip_ansi(text).splitlines()[-ADDON_LOG_LINES:])
        except Exception as error:  # noqa: BLE001
            LOG.info('Reading this app\'s log for the report failed (%s)', type(error).__name__)
            return None

    async def ha_log(self, names, full):
        """Home Assistant's log lines about the screen and the warnings it kept (system_log/list), or None when neither
        could be read. Under the Supervisor, Home Assistant logs to the journal, which the Supervisor serves (/core/logs;
        the role homeassistant of config.yaml); elsewhere the log file of this run (REST /api/error_log)."""
        ha, supervisor = self.manager.ha, os.environ.get('SUPERVISOR_TOKEN', '')
        base, token = getattr(ha, 'base', None), getattr(ha, 'token', None)
        parts = None
        if supervisor:
            parts = await self.log_part("Home Assistant's log (journal)", f'http://supervisor/core/logs?lines={HA_LOG_LINES * 4}',
                                        {'Authorization': f'Bearer {supervisor}', 'Accept': 'text/plain'}, names, full)
        if parts is None and base and token:
            parts = await self.log_part('home-assistant.log', f'{base}/error_log', {'Authorization': f'Bearer {token}'}, names, full)
        try:
            entries = await ha.request('system_log/list')
        except Exception as error:  # noqa: BLE001
            LOG.info('Reading Home Assistant\'s warnings for the report failed (%s)', type(error).__name__)
            entries = None
        if isinstance(entries, list):
            kept = entries if full else entries_about(entries, names)
            parts = [*(parts or []), '', '# Warnings and errors Home Assistant kept (system_log, newest first)',
                     system_log_text(kept, everything=full)]
        return None if parts is None else '\n'.join(parts)

    async def log_part(self, what, url, headers, names, full):
        """The lines of the log at `url` under a heading, or None when it gives none."""
        session = getattr(self.manager.ha, 'session', None)
        if session is None:
            return None
        try:
            async with session.get(url, headers=headers, timeout=ClientTimeout(total=30)) as response:
                if response.status != 200:
                    LOG.info('No %s for the report (%s)', what, response.status)
                    return None
                lines = ha_log_lines(strip_ansi(await response.text()), names, everything=full)
        except Exception as error:  # noqa: BLE001
            LOG.info('Reading %s for the report failed (%s)', what, type(error).__name__)
            return None
        return [f'# {what}, {"every ESPHome line" if full else "lines about this screen"} ({len(lines)})', *lines]

    def build_log(self, profile):
        if not profile:
            return None
        queue = getattr(self.manager, 'build_queue', None)
        for build in reversed(list(getattr(queue, 'ended', []) or [])):
            if getattr(build, 'file', None) == profile and getattr(build, 'logs', None):
                return f"# Build {build.id} ({build.action}, {build.state}, {build.reason or ''})\n" + '\n'.join(build.logs)
        return None
