"""One build on a build server, from the packed YAML to the firmware staged here. tests/test_build_server.py"""
import asyncio
import base64
import contextlib
import gzip
import hashlib
import os
from pathlib import Path
import re
import secrets
import time

import aiohttp

from build_server.bundle import follows_branch, make_bundle, REUSE_MOVING_SECONDS, stage_artifacts
from build_server.link import Job, STEP_SECONDS
from build_server.words import Failed, Fallback, said, text_of

# Raw bytes of the bundle per frame, as Device Builder sends them: under its 60 KiB frame limit once in base64 and JSON.
CHUNK = 32 * 1024
ACK_SECONDS = 60            # the receiver's answer to a whole bundle
BUILD_SECONDS = 7200        # as long as a build here may take
ARTIFACTS_SECONDS = 600
# A terminal's colour codes as the server's log lines carry them, written out ("\\033[32m") rather than as the byte.
ESCAPED = re.compile(r'\\(?:033|x1[bB]|u001[bB]|e)\[[0-9;?]*[A-Za-z]')


class ServerBuild:
    """`profile` is a screen's YAML in the ESPHome folder `root`; `log` takes one line of the build's log, `phase` each
    step for the page: bundle, send, queued, build, fetch; `packing` is held while the YAML is packed here."""

    def __init__(self, server, link, profile, root, data, env, log, phase, fresh=False, packing=contextlib.nullcontext):
        self.server, self.link, self.log, self.phase, self.fresh = server, link, log, phase, fresh
        self.profile, self.root, self.data, self.env = profile, root, data, env
        self.packing = packing
        self.stem = profile.name.removesuffix('.yaml')
        self.symbols = server.home.symbols   # as it was when this build began: the bundle asks for what is kept
        self.name, self.its_esphome = server.name, server.row['esphome']
        # The jobs the server was sent, each from its first frame on: a cancel names the last, also before its ack came
        # (GitHub #499: a person cancels while the bundle goes over or the server has not answered yet).
        self.sent = []

    async def run(self):
        """The images it made: {'factory', 'ota', 'table'}. Raises Fallback (build here) or Failed."""
        started = time.monotonic()
        self.server.build_began(self.profile.name)
        try:
            self.phase('bundle')
            async with self.packing():
                bundle = await make_bundle(self.profile, self.root, self.env, self.log, self.symbols)
            # What is in it, not the gzip around it, whose header carries the time it was packed.
            # And whether its debug information is kept: a YAML with build flags of its own is the same bundle either way.
            digest = (self.symbols, hashlib.sha256(gzip.decompress(bundle)).hexdigest())
            if images := self.made_before(digest):
                return images
            if self.fresh:
                await self.empty_folder(bundle)
            took = time.monotonic()
            images = await self.compile(bundle)
            self.server.home.built[self.profile.name] = (digest, images, self.name, time.time())
            seconds = round(time.monotonic() - started)
            self.log(f'Build server: built on {self.name} in {seconds // 60} min {seconds % 60} s.')
            self.server.build_ended(self.profile.name, where='server', server=self.name,
                                     seconds=round(time.monotonic() - took))
            return images
        except asyncio.CancelledError:
            # Stopped here (a person cancelled the build, the app stops): the server stops the job it was sent.
            await self.cancel()
            raise
        except Fallback as fallback:
            # What the server said of an ESPHome it could not install (its own sentence and the end of its pip run,
            # said): the card shows it under its advice to update the server, since only that says what the server lacks.
            detail = {'detail': fallback.detail} if fallback.reason == 'provision' and fallback.detail else {}
            self.server.build_ended(self.profile.name, where='here', server=self.name, reason=fallback.reason, **detail)
            if fallback.reason == 'lost':
                await self.cancel()
            raise
        except Failed:
            self.server.build_ended(self.profile.name, where='server', server=self.name, failed=True)
            raise
        finally:
            for number in self.sent:
                self.link.jobs.pop(number, None)
            self.server.build_over()

    def step(self, step):
        self.phase(step)
        self.server.build_at(step)

    def made_before(self, digest):
        """The images of the last build of this very YAML, unless its sources may have moved since; None when it builds."""
        before = None if self.fresh else self.server.home.built.get(self.profile.name)
        if not before:
            return None
        was, images, name, at = before
        if was != digest or not all(path is None or path.is_file() for path in images.values()):
            return None
        now = time.time()
        if now - at >= REUSE_MOVING_SECONDS and follows_branch(self.profile):
            return None
        self.log(f'Build server: the YAML is the same as in the build {name} just made; using that firmware.')
        for path in images.values():
            if path is not None:
                os.utime(path, (now, now))   # the newest again, over a build made here meanwhile
        return images

    async def empty_folder(self, bundle):
        """`esphome clean` on the server, a job of target "clean" on the same bundle, as Firmware.clean_build does here: a
        plugin part changed, and a component the earlier build left behind (screen camera's empty esp_h264 for a build
        without video) would shadow the real one and fail the build. Seen on a reTerminal D1001 going from Screen camera
        0.2.0 to 0.6.13 with Video, 2026-10-29."""
        self.log(f'A plugin part changed: {self.name} empties its build folder for this screen first.')
        self.step('send')
        await self.follow(await self.submit(bundle, 'clean'), self.server.build_at)

    async def compile(self, bundle):
        self.log(f'Build server: sending the YAML to {self.name} ({max(1, round(len(bundle) / 1024))} KB).')
        self.step('send')
        job = await self.submit(bundle, 'compile')
        self.step('queued')
        self.log(f'Build server: {self.name} took the build. ESPHome {self.server.home.esphome or "(its own)"}{self.beside()}')
        await self.follow(job, self.step)
        self.step('fetch')
        self.log(f'Build server: fetching the firmware from {self.name}.')
        try:
            await self.link.send({'type': 'download_artifacts', 'job_id': job.id})
        except Exception as error:  # noqa: BLE001
            raise Fallback('lost', str(error)) from None
        return await asyncio.to_thread(stage_artifacts, await self.artifacts(job), Path(self.data) / 'build' / self.stem / 'server',
                                       self.symbols)

    def beside(self):
        if self.server.home.esphome in ('', self.its_esphome):
            return ''
        return f' is installed there once for this, beside its own {self.its_esphome}.' if self.its_esphome else '.'

    async def cancel(self):
        if self.sent:
            with contextlib.suppress(Exception):
                await asyncio.wait_for(self.link.send({'type': 'cancel_job', 'job_id': self.sent[-1]}), STEP_SECONDS)

    # ----- One job

    async def submit(self, bundle, target):
        """One job to the server: its header, the bundle in chunks, and its ack. `target` is "compile" or "clean"."""
        number = secrets.token_hex(12)
        self.sent.append(number)
        job = self.link.jobs[number] = Job(number)
        header = {'type': 'submit_job', 'job_id': number, 'configuration_filename': self.profile.name, 'target': target,
                  'total_bundle_bytes': len(bundle), 'num_chunks': (len(bundle) + CHUNK - 1) // CHUNK,
                  'bundle_sha256': hashlib.sha256(bundle).hexdigest(), 'device_name': self.stem,
                  'device_friendly_name': self.stem, 'target_esphome_version': self.server.home.esphome, 'skip_bootloader': False}
        try:
            await self.link.send(header)
            for index in range(header['num_chunks']):
                part = bundle[index * CHUNK:(index + 1) * CHUNK]
                await self.link.send({'type': 'submit_job_chunk', 'job_id': number, 'chunk_index': index,
                                      'data_b64': base64.b64encode(part).decode(), 'is_last': index == header['num_chunks'] - 1})
            ack = await asyncio.wait_for(job.ack, ACK_SECONDS)
        except (asyncio.TimeoutError, ConnectionError, aiohttp.ClientError, OSError, RuntimeError) as error:
            raise Fallback('lost', str(error)) from None
        if not ack.get('accepted'):
            raise Fallback('refused_job', text_of(ack.get('reason'), 80))
        return job

    async def follow(self, job, told):
        """The build on the server until it ended: its log lines here, its steps to `told`."""
        deadline = time.monotonic() + BUILD_SECONDS
        while True:
            try:
                kind, value = await asyncio.wait_for(job.events.get(), max(1, deadline - time.monotonic()))
            except asyncio.TimeoutError:
                raise Fallback('lost', 'the build took longer than two hours') from None
            await asyncio.sleep(0)   # lines already here come without a wait (Link.run): the app gets its turn
            if kind == 'output':
                if isinstance(value, str):
                    self.log(ESCAPED.sub('', value))
            elif kind == 'lost':
                raise Fallback('lost', value)
            elif kind == 'state':
                status = value.get('status')
                if status == 'running':
                    told('build')
                elif status == 'completed':
                    return
                elif status == 'failed':
                    message = said(value.get('error_message'))
                    if value.get('failure_reason') == 'provision':
                        raise Fallback('provision', message)
                    raise Failed(f'The build failed on {self.name}' + (f': {message}' if message else '; see the log.'))
                elif status == 'cancelled':
                    raise Fallback('cancelled', text_of(value.get('error_message'), 300))

    async def artifacts(self, job):
        """The firmware's archive, whole and as the server made it."""
        deadline = time.monotonic() + ARTIFACTS_SECONDS
        while True:
            try:
                kind, value = await asyncio.wait_for(job.events.get(), max(1, deadline - time.monotonic()))
            except asyncio.TimeoutError:
                raise Fallback('fetch', 'no firmware came back') from None
            if kind == 'lost':
                raise Fallback('lost', value)
            if kind != 'artifacts':
                continue
            if not value.get('accepted'):
                raise Fallback('fetch', text_of(value.get('detail') or value.get('reason'), 200))
            got = job.artifacts
            if got is None:
                raise Fallback('fetch', 'the firmware came back incomplete')
            data = b''.join(got['parts'])
            if len(data) != got['size'] or hashlib.sha256(data).hexdigest() != got['sha256']:
                raise Fallback('fetch', 'the firmware came back damaged')
            return data
