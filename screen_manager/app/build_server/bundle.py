"""What goes to a build server and what comes back: the screen's YAML packed, and the firmware laid out as a build here
leaves it. tests/test_build_server.py"""
import asyncio
import contextlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import tarfile
import tempfile
import time

import build_files
from build_server.link import ARTIFACTS_MAX
from build_server.words import Fallback

BUNDLE_SECONDS = 300
# What travels back that this app leaves, unless the person keeps the debug information (BuildServer.symbols): it is by far
# the largest part of a build.
SKIP_SUFFIXES = ('.elf', '.map')
# So the server's linker leaves them out. Device Builder packs the ELF, from 1.30.0 on twice (its #3155), and refuses a
# bundle over 256 MiB unpacked. Measured on a Guition 10.1, 2026-12-23: an ELF of 135 MiB made that 287 MiB, without its
# debug symbols the ELF is 11 MiB, the bundle 39 and what goes over the network 16 instead of 102; the firmware is the
# same but for its checksums. A build made here keeps them, for reading a crash (reports/crashes.py). With the debug
# information kept the linker packs it instead, which loses nothing: an ELF of 54 MiB, a bundle of 125, 102 on the network.
STRIP_FLAG, PACK_FLAG = '-Wl,--strip-debug', '-Wl,--compress-debug-sections=zlib'
ESPHOME_BLOCK = re.compile(r'(?m)^esphome:[ \t]*(?:#.*)?\n(?:[ \t]*(?:#.*)?\n)*([ ]+)(?=[^\s#])')

# A screen's YAML whose packages come from a ref that moves builds something else after every push with the same text:
# the server fetches the ref as it builds, the bundle carries only the YAML. Its build is taken again only this long
# after it was made, the build and the install of one update. The rule is about what a ref is, never a list of names:
# a ref that always means the same sources is a release tag (`screens-v0.4.110`) or a full commit hash (40 hex
# characters), and everything else may move: main, dev, release-candidate, a hotfix branch, a short hash (which may be
# a branch's name), a substitution, a name nobody here knows. Every ref the YAML names counts: the `ref:` of a package
# and GITHUB_REF, which the package fetches its components and fonts with; a YAML that names none says nothing of its
# sources and counts as moving too. Seen 2026-10-29: a reinstall from dev took the build of 37 minutes before and
# installed the firmware the screen already had. Seen 2026-12-01, when only main and dev counted as moving: two rounds
# of installs from release-candidate, pushed anew in between, ended well with the firmware of the day before.
REUSE_MOVING_SECONDS = 120
REF_LINE = re.compile(r'(?m)^[ \t]+(?:ref|GITHUB_REF):[ \t]*(.*)$')
FIXED_REF = re.compile(r'(["\']?)(?:screens-v\d+(?:\.\d+)*|[0-9a-fA-F]{40})\1[ \t]*(?:#.*)?')


def follows_branch(profile):
    """True when the sources of the screen's YAML may move: a ref it names is no release tag and no full commit hash
    (FIXED_REF), or it names none; also when it cannot be read."""
    try:
        refs = REF_LINE.findall(Path(profile).read_text())
    except (OSError, UnicodeDecodeError):
        return True
    return not refs or not all(FIXED_REF.fullmatch(ref) for ref in refs)


async def make_bundle(profile, root, env, log, symbols=False):
    """`esphome bundle` of the screen's YAML, with the plugins kept in a folder beside the ESPHome folder put inside it
    (bundle_folder_plugins): ESPHome leaves out what lies outside its folder, and the server has only the bundle."""
    with tempfile.TemporaryDirectory(prefix='tessera-bundle-') as folder:
        out = Path(folder) / 'bundle.tar.gz'
        process = await asyncio.create_subprocess_exec('esphome', 'bundle', str(profile), '-o', str(out), cwd=root, env=env,
                                                       stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT,
                                                       start_new_session=True)
        lines = []
        try:
            async with asyncio.timeout(BUNDLE_SECONDS):
                async for line in process.stdout:
                    lines.append(line.decode(errors='replace').rstrip())
                code = await process.wait()
        except (asyncio.TimeoutError, asyncio.CancelledError):
            with contextlib.suppress(ProcessLookupError):
                process.kill()
            await process.wait()
            raise Fallback('bundle', 'packing the YAML took too long') from None
        if code or not out.is_file():
            for line in lines[-20:]:
                log(line)
            raise Fallback('bundle', lines[-1] if lines else f'esphome bundle exited {code}')
        data = out.read_bytes()
    data = await asyncio.to_thread(bundle_folder_plugins, data, Path(root), profile.name.removesuffix('.yaml'))
    return await asyncio.to_thread(link_with, data, profile.name, PACK_FLAG if symbols else STRIP_FLAG)


def with_link_flag(text, flag):
    """A screen's YAML with `flag` among the `build_flags:` of its `esphome:` block; ESPHome adds those of the
    packages to it. Unchanged when it has no such block or names build flags there itself: the build then goes as it is."""
    found = ESPHOME_BLOCK.search(text)
    if not found:
        return text
    indent = found.group(1)
    block = re.split(r'(?m)^(?=[^\s#])', text[found.start(1):], maxsplit=1)[0]
    if re.search(rf'(?m)^{indent}build_flags:', block):
        return text
    return f'{text[:found.start(1)]}{indent}build_flags: ["{flag}"]\n{text[found.start(1):]}'


def link_with(data, name, flag):
    """The bundle whose main YAML `name` gives the server's linker `flag` (with_link_flag). The screen's own file in the
    ESPHome folder is never touched."""
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tar:
        members = tar.getmembers()
        main = next((member for member in members if member.name == name and member.isfile()), None)
        if main is None:
            return data
        try:
            text = tar.extractfile(main).read().decode()
        except UnicodeDecodeError:
            return data
        flagged = with_link_flag(text, flag)
        if flagged == text:
            return data
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode='w:gz') as new:
            for member in members:
                if member is main:
                    _add(new, name, flagged.encode())
                else:
                    new.addfile(member, tar.extractfile(member) if member.isfile() else None)
        return out.getvalue()


def bundle_folder_plugins(data, root, stem, folder='tessera-plugins'):
    """The bundle with the plugins a screen takes from a folder beside the ESPHome folder (docs/PLUGINS.md, `../<folder>/`)
    copied into it, and the screen's plugins file pointing there. Returns `data` unchanged when it has none."""
    sidecar = f'{stem}.plugins.yaml'
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tar:
        members = {member.name: member for member in tar.getmembers()}
        if sidecar not in members:
            return data
        text = tar.extractfile(members[sidecar]).read().decode()
        ids = sorted(set(re.findall(rf'\.\./{re.escape(folder)}/([A-Za-z0-9_-]+)', text)))
        if not ids:
            return data
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode='w:gz') as new:
            for name, member in members.items():
                if name == sidecar:
                    _add(new, name, text.replace(f'../{folder}/', f'{folder}/').encode())
                elif name == 'manifest.json':
                    manifest = json.loads(tar.extractfile(member).read())
                    extra = [f'{folder}/{p.relative_to(root.parent / folder)}' for plugin in ids
                             for p in sorted((root.parent / folder / plugin).rglob('*')) if _plain(p)]
                    manifest['files'] = list(manifest.get('files') or []) + extra
                    _add(new, name, json.dumps(manifest, indent=2).encode())
                else:
                    new.addfile(member, tar.extractfile(member) if member.isfile() else None)
            for plugin in ids:
                base = root.parent / folder / plugin
                for path in sorted(base.rglob('*')):
                    if _plain(path):
                        _add(new, f'{folder}/{path.relative_to(root.parent / folder)}', path.read_bytes())
        return out.getvalue()


def _plain(path):
    return path.is_file() and not path.is_symlink() and '__pycache__' not in path.parts and not path.name.startswith('.')


def _add(tar, name, payload):
    info = tarfile.TarInfo(name=name)
    info.size, info.mode, info.mtime = len(payload), 0o644, 0
    tar.addfile(info, io.BytesIO(payload))


def stage_artifacts(archive, target, symbols=False):
    """The build the server sent back, into `target` (data/build/<profile>/server) as a local build lays it out, so the
    app's own lookups find it (Firmware.FACTORY_IMAGES, OTA_IMAGES): {'factory', 'ota', 'table'} paths, None where the
    build made none. Only plain files inside `target`; the debug symbols stay out,
    unless `symbols`: then the ELF is kept as build/firmware.elf."""
    target = Path(target)
    if target.exists():
        shutil.rmtree(target)
    target.mkdir(parents=True)
    root = target.resolve()
    storage = {}
    total, kept = 0, None
    with tarfile.open(fileobj=io.BytesIO(archive), mode='r:gz') as tar:
        for member in tar.getmembers():
            name = PurePosixPath(member.name)
            if not member.isfile() or name.is_absolute() or '..' in name.parts or '\\' in member.name:
                continue
            if member.name == 'storage.json':
                with contextlib.suppress(ValueError):
                    storage = json.loads(tar.extractfile(member).read())
                continue
            if symbols and not kept and name.suffix == '.elf' and member.size <= ARTIFACTS_MAX:
                # Under the name a crash is read by (reports.Decoder); Device Builder 1.30 sends it under two.
                kept = target / 'build' / 'firmware.elf'
                kept.parent.mkdir(parents=True, exist_ok=True)
                with tar.extractfile(member) as source, open(kept, 'wb') as sink:
                    shutil.copyfileobj(source, sink)
                continue
            if name.suffix in SKIP_SUFFIXES or member.name in ('idedata.json', 'platformio.ini'):
                continue
            total += member.size
            if total > ARTIFACTS_MAX:
                raise Fallback('fetch', 'the firmware came back too large')
            path = (target / member.name).resolve()
            if not path.is_relative_to(root):
                continue
            path.parent.mkdir(parents=True, exist_ok=True)
            with tar.extractfile(member) as source, open(path, 'wb') as sink:
                shutil.copyfileobj(source, sink)
    node = storage.get('name') if isinstance(storage.get('name'), str) and re.fullmatch(r'[A-Za-z0-9_-]+', storage['name']) else None

    def first(*patterns):
        for pattern in patterns:
            found = sorted(target.glob(pattern))
            if found:
                return found[0]
        return None
    factory = first(*build_files.in_node('firmware.factory.bin'))
    ota = first(*build_files.in_node('firmware.ota.bin'), *([f'build/{node}.bin'] if node else []),
                '.pioenvs/*/firmware.bin')
    # With ESPHome's own ESP-IDF the image an update sends is build/<node>.bin: beside it under the name the app looks
    # for (Firmware.OTA_IMAGES), so its size and its room for plugins read as for a build made here.
    if ota is not None and ota.parent == target / 'build' and ota.name != 'firmware.ota.bin':
        shutil.copyfile(ota, target / 'build' / 'firmware.ota.bin')
        ota = target / 'build' / 'firmware.ota.bin'
    table = first('build/partition_table/partition-table.bin', '.pioenvs/*/partitions.bin')
    if factory is None and ota is None:
        raise Fallback('fetch', 'the server sent no firmware image')
    # Newer than any build made here before, so the app's lookups (the newest wins) take these.
    now = time.time()
    for path in target.rglob('*'):
        if path.is_file():
            os.utime(path, (now, now))
    return {'factory': factory, 'ota': ota, 'table': table}
