"""A crash as the screen kept it from its previous boot: its lines out of the log, what they say, the addresses decoded,
and the crashes seen so far (/data/crashes.json). tests/test_reports.py"""
import asyncio
import contextlib
from datetime import datetime, timezone
import glob
import hashlib
import json
import os
from pathlib import Path
import re
import time

import atomic
import build_files

CRASHES_KEPT = 10
WEEK = 7 * 86400
ADDRESS = re.compile(r'0x4[0-9a-fA-F]{7}')
# A log line's prefix is `[E][esp32.crash:437]:` on the screen (a colon after the brackets) and `[E][esp32.crash:437]`
# in older logs and tests: the keyword follows either.
CRASH_LINE = re.compile(r'CRASH DETECTED ON PREVIOUS BOOT|THE MAIN LOOP AT THE LAST TASK WATCHDOG|THE ESP_TIMER TASK AT THE LAST TASK WATCHDOG'
                        r'|INTERNAL RAM ON PREVIOUS BOOT|ABORT ON PREVIOUS BOOT'
                        r'|^\s*(?:\[[^\]]*\]\s*)*:?\s*(?:Reason|PC|EXCVADDR|MTVAL|BT\d+|LOOP\d+|TIMER\d+|Backtrace|MEPC|RA|Use|Lowest|Failed|Details|AT\d+)\s*:'
                        r'|assert failed: 0x4|Guru Meditation|abort\(\) was called|Panic|rst:0x|Reset Reason|ELF file SHA256|Crashed core'
                        # The last PPA calls of the previous boot (ppa_trace.h): the one that never came back is the stop.
                        r'|The last PPA calls of the previous boot|\[ppa_guard[^\]]*\]:?\s*#\d+ at \d+ ms')
RESET_LINE = re.compile(r'Reset Reason:\s*(.+?)\s*$')
REASON_LINE = re.compile(r'Reason:\s*(.+?)\s*$')
ELF_LINE = re.compile(r'ELF file SHA256:\s*([0-9a-f]+)')
HARMLESS_RESETS = ('power on', 'software reset', 'reboot request', 'deep sleep', 'unknown', 'usb', 'jtag', 'external')


def now_iso(clock=time.time):
    return datetime.fromtimestamp(clock(), timezone.utc).isoformat(timespec='seconds').replace('+00:00', 'Z')


def epoch(iso):
    try:
        return datetime.fromisoformat(str(iso).replace('Z', '+00:00')).timestamp()
    except (ValueError, TypeError):
        return 0


def crash_lines(lines):
    """The crash block and the reset reason out of a screen's log, as the first subscriber after a reboot sees them."""
    return [l for l in lines if CRASH_LINE.search(l)]


def crash_summary(lines, clock=time.time):
    """{'at', 'reason', 'reset', 'elf', 'lines'} from a screen's log lines, or None when they hold no crash: a reset
    reason ESPHome calls harmless (power on, a reboot it asked for) is not a crash."""
    kept = crash_lines(lines)
    reason = reset = elf = None
    for line in kept:
        m = REASON_LINE.search(line)
        if m and 'Reset Reason' not in line and reason is None:
            reason = m.group(1)
        m = RESET_LINE.search(line)
        if m:
            reset = m.group(1)
        m = ELF_LINE.search(line)
        if m:
            elf = m.group(1)
    crashed = any('CRASH DETECTED' in l or 'assert failed' in l or 'Guru Meditation' in l or 'abort()' in l for l in kept)
    if not crashed and (reset is None or reset.lower().startswith(HARMLESS_RESETS)):
        return None
    return {'at': now_iso(clock), 'reason': reason or reset or 'unknown', 'reset': reset, 'elf': elf, 'lines': kept[:80]}


class Decoder:
    """addr2line over the ELF of a screen's own build (under /data/build/<stem>, where build_files.in_build says), with
    the toolchain ESP-IDF wrote into its CMakeCache beside it; a build server's build left
    its ELF only with BuildServer.symbols on."""

    def __init__(self, data):
        self.data = Path(data)

    def elf(self, stem):
        # Where the update finds its images too (build_files.in_build, GitHub #463).
        for pattern in build_files.in_build('firmware.elf'):
            found = [Path(p) for p in glob.glob(str(self.data / 'build' / stem / pattern)) if Path(p).is_file()]
            if found:
                return max(found, key=lambda path: path.stat().st_mtime_ns)
        return None

    def addr2line(self, stem, chip=''):
        elf = self.elf(stem)
        for cache in [elf.parent / 'CMakeCache.txt'] if elf else []:
            with contextlib.suppress(OSError, UnicodeDecodeError):
                for line in cache.read_text().splitlines():
                    if line.startswith('CMAKE_ADDR2LINE:') and '=' in line:
                        path = line.split('=', 1)[1].strip()
                        if path and Path(path).exists():
                            return path
        family = 'riscv32' if chip in ('esp32p4', 'esp32c6', 'esp32c3', 'esp32h2') else 'xtensa'
        idf = os.environ.get('ESPHOME_ESP_IDF_PREFIX', str(self.data / 'idf'))
        for root in (idf, str(Path.home() / '.platformio' / 'packages')):
            found = sorted(glob.glob(f'{root}/**/bin/{family}-*-addr2line', recursive=True))
            if found:
                return found[-1]
        return None

    @staticmethod
    def elf_sha(path):
        digest = hashlib.sha256()
        with open(path, 'rb') as f:
            for block in iter(lambda: f.read(1 << 20), b''):
                digest.update(block)
        return digest.hexdigest()

    async def decode(self, stem, chip, lines, expected_sha=None):
        """['0x4...: function at file:line', ...] for every address in the crash lines, or [] without an ELF or a tool;
        a mismatching ELF (another build than the one that crashed) decodes nothing and says why."""
        elf = self.elf(stem) if stem else None
        if elf is None:
            return [], 'no_elf'
        if expected_sha and not self.elf_sha(elf).startswith(expected_sha):
            return [], 'elf_mismatch'
        tool = self.addr2line(stem, chip)
        if tool is None:
            return [], 'no_addr2line'
        addresses = []
        for line in lines:
            for address in ADDRESS.findall(line):
                if address not in addresses:
                    addresses.append(address)
        if not addresses:
            return [], None
        try:
            process = await asyncio.create_subprocess_exec(tool, '-pfiaC', '-e', str(elf), *addresses[:64],
                                                           stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL)
            out, _ = await asyncio.wait_for(process.communicate(), 30)
        except (OSError, asyncio.TimeoutError):
            return [], 'decode_failed'
        decoded = [l.strip() for l in out.decode('utf-8', 'replace').splitlines() if l.strip() and '?? ??:0' not in l]
        return decoded, None


class CrashStore:
    """/data/crashes.json: per inbox the crashes seen, newest last, with the "Last boot" value they followed."""

    def __init__(self, path):
        self.path = Path(path)
        self.data = {}
        try:
            data = json.loads(self.path.read_text())
            if isinstance(data, dict) and data.get('version') == 1:
                self.data = data.get('screens') or {}
        except (OSError, ValueError):
            self.data = {}

    def save(self):
        with contextlib.suppress(OSError):
            atomic.write_json(self.path, {'version': 1, 'screens': self.data})

    def record(self, inbox):
        return self.data.setdefault(inbox, {'boot': None, 'crashes': [], 'captured': 0})

    def add(self, inbox, crash):
        record = self.record(inbox)
        record['crashes'] = (record['crashes'] + [crash])[-CRASHES_KEPT:]
        self.save()

    def last(self, inbox, clock=time.time):
        """The last crash of a screen as the page shows it, or None."""
        crashes = self.record(inbox).get('crashes') or []
        if not crashes:
            return None
        last = crashes[-1]
        week = [c for c in crashes if epoch(c.get('at')) >= clock() - WEEK]
        return {'at': last.get('at'), 'reason': last.get('reason'), 'decoded': last.get('decoded') or [], 'count': len(week)}

    def forget(self, inbox):
        if self.data.pop(inbox, None) is not None:
            self.save()
