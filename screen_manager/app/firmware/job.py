"""One ESPHome job (firmware/jobs.py runs it): what it is, what the page shows of it, its log and the command it has running.
Two builds can run at once, on different computers, so nothing of a job is kept with Firmware itself.
tests/test_build_servers.py"""
import asyncio
import contextlib
import os
import re
import signal

import build_logs
import build_memory
from build_server.choice import Choice

BUILD_SECONDS = 7200
TOO_SLOW = ' This machine may be too slow to build this screen: a build server on a faster computer can do it instead.'
LOG_LINES = 300
# A terminal's colour and line codes (ninja's "erase to the end of the line", GCC's colours), which a log has no use for.
ANSI = re.compile(r'\x1b\[[0-9;?]*[A-Za-z]')


def terminal_line(text):
    """A line of ESPHome's output as a terminal shows it (app 0.4.63): ninja writes its count again and again over one
    line, each update after a carriage return, so only the last one stands; its colour codes go."""
    parts = [part for part in ANSI.sub('', text.rstrip('\r\n')).split('\r') if part.strip()]
    return parts[-1].rstrip() if parts else ''


class Alone:
    """Where a job without a build line runs (a test, tools/build_cache.py): nothing else builds, so it has this machine
    and any build server to itself. In the app the line gives its own (build_queue.Seat), which answers the same."""

    packing = contextlib.nullcontext   # held while the YAML is packed here for a server

    def __init__(self, servers=None):
        self.servers = servers

    async def compile(self, tried):
        """(the build server this compile goes to or None, the choice: build_server/choice.py)."""
        choice = self.servers.choose(tried) if self.servers else Choice('here')
        return self.servers.find(choice.id) if choice.kind == 'server' else None, choice

    async def machine(self):
        """This machine's turn, for ESPHome's own work here: an upload, a check."""

    def compiled(self):
        """The compile is over: its computer is free."""


class Job:
    def __init__(self, facts, places, secrets=(), changed=lambda: None):
        self.facts = facts      # what the page shows of it
        self.places = places    # where it may run (Alone, build_queue.Seat)
        self.secrets = secrets  # what its log must not show
        self.changed = changed
        self.logs = build_logs.Tee(LOG_LINES)   # also written to disk while a build runs (build_logs.py)
        self.task = self.process = None

    @property
    def state(self):
        return self.facts.get('state')

    def tell(self, **facts):
        self.facts.update(facts)
        self.changed()

    def redact(self, text):
        text = re.sub(r'\x1b\[[0-?]*[ -/]*[@-~]', '', text)
        for value in self.secrets:
            if len(value) >= 3:
                text = text.replace(value, '[redacted]')
        return re.sub(r'(?i)((?:password|encryption.key|token|ssid)\s*[:=]\s*).+', r'\1[redacted]', text)[:1500]

    async def esphome(self, stage, cmd, root, env):
        """One ESPHome command, its output into the log line by line. (exit code, whether a line of a compile said a
        compiler was stopped for lack of memory: build_memory.killed)."""
        self.logs.append('ESPHome: ' + stage)
        killed = False
        self.process = await asyncio.create_subprocess_exec(
            *cmd, cwd=root, env=env, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT,
            limit=1024 * 1024, start_new_session=True)
        try:
            async with asyncio.timeout(BUILD_SECONDS):
                async for line in self.process.stdout:
                    text = self.redact(terminal_line(line.decode(errors='replace')))
                    killed = killed or (stage == 'compile' and build_memory.killed(text))
                    self.logs.append(text)
                code = await self.process.wait()
                return code, killed or (stage == 'compile' and build_memory.killed_exit(code))
        except TimeoutError:
            # A TimeoutError has no words of its own: without these the log would end in an empty line.
            raise RuntimeError(f'ESPHome {stage} took longer than {BUILD_SECONDS // 3600} hours and was stopped.'
                               + (TOO_SLOW if stage == 'compile' else '')) from None

    async def stop_process(self):
        """End ESPHome with everything it started, when the job ends before it."""
        if self.process and self.process.returncode is None:
            os.killpg(self.process.pid, signal.SIGTERM)
            try:
                await asyncio.wait_for(self.process.wait(), 10)
            except TimeoutError:
                os.killpg(self.process.pid, signal.SIGKILL)
                await self.process.wait()
        self.process = None
