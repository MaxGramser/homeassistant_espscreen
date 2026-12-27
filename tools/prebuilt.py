#!/usr/bin/env python3
"""Build one prebuilt firmware (docs/PREBUILT.md, .github/workflows/prebuilt.yml).

    python3 tools/prebuilt.py build BOARD OUT_DIR [--branch dev] [--esphome PROGRAM]
    python3 tools/prebuilt.py manifest REF COMMIT OUT_FILE [--previous FILE] [--built DIR] [--building]
    python3 tools/prebuilt.py boards [--ref REF --commit COMMIT --previous FILE]

BOARD is one of `boards`: a board, or a board with another part than the usual one (`sensecapd1-dx`). One firmware for
every screen of it: this checkout's packages and components, `smart_display: passport: true`, and
placeholders for everything that is one screen's own, which its passport replaces at the start (passport.h). A board with a
camera sensor gets the plugin Screen camera, at the release the plugins index of the branch offers.

`build` leaves OUT_DIR/<board>.bin.gz (the whole flash image) and OUT_DIR/<board>.json, what the app needs to know of it.
`manifest` puts those together in the one file the app reads (screen_manager/app/prebuilt.py): `--building` before the
builds, so the app can say they are on their way, and `--built` after them. `stale` lists the files that may go.
`boards` lists what to build; with the manifest there is, a release's boards that are ready at that commit are left out.
"""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.request

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'screen_manager/app'))
import passport  # noqa: E402
import prebuilt_variants  # noqa: E402

WORK = REPO / '.prebuilt'
CAMERA = 'screen_camera'
INDEX = 'https://raw.githubusercontent.com/MaxGramser/tessera-plugins/{branch}/index.json'
# Where a chip's bootloader starts in its flash; its header says which silicon revisions it runs on.
BOOTLOADERS = {'ESP32-P4': 0x2000, 'ESP32-S3': 0, 'ESP32': 0x1000}
# The build's stand-ins. Anyone can read them here, so a screen never runs on them: without a passport the firmware takes
# random keys and no network (passport.cpp).
PLACEHOLDERS = {'api_encryption_key': 'VGVzc2VyYSBwcmVidWlsdCBmaXJtd2FyZSBrZXkhISE=', 'ota_password': 'tessera-prebuilt',
                'wifi_ssid': 'tessera-prebuilt', 'wifi_password': 'tessera-prebuilt', 'ap_password': 'tessera-prebuilt'}
NAME = 'tessera-prebuilt'


def shapes():
    return json.loads((REPO / 'screen_manager/app/boards.json').read_text())


def variants():
    """{key: (board, parts)} of every firmware to build, as the app asks for them (screen_manager/app/prebuilt_variants.py)."""
    return prebuilt_variants.variants(shapes())


def camera_parts(features, manifest):
    """The parts a new screen takes with the plugin: those it proposes, on a board that has what they need."""
    return [part for part in manifest.get('parts') or [] if part.get('default') and set(part.get('features') or []) <= features]


def fetch(url, tries=5, wait=10):
    """What is at `url`. GitHub now and then answers one of nine builds that start together with a 503: asked again."""
    for left in reversed(range(tries)):
        try:
            with urllib.request.urlopen(url, timeout=30) as answer:
                return answer.read()
        except OSError as error:   # urllib's own errors are OSErrors
            if not left:
                raise
            print(f'{url}: {error}; again in {wait} s', flush=True)
            time.sleep(wait)
            wait *= 2


def camera(branch):
    """The release of Screen camera the plugins index offers: (repo, folder, commit, manifest)."""
    index = json.loads(fetch(INDEX.format(branch=branch)))
    entry = next(entry for entry in index['plugins'] if entry['id'] == CAMERA)
    return entry['repo'], entry['path'], entry['release']['sha'], entry['manifest']


def languages():
    """The languages a prebuilt firmware speaks: all but those in letters its fonts lack (docs/TRANSLATING.md)."""
    files = sorted((REPO / 'screen_manager/translations').glob('*.json'))
    return [path.stem for path in files if (json.loads(path.read_text()).get('_meta') or {}).get('script', 'latin') == 'latin']


def profile(variant, branch):
    """(the YAML of the build, the plugins in it as the app records them)."""
    board, parts = variants()[variant]
    shape = shapes()[board]
    text = (REPO / f'checkout/{board}.yaml').read_text()
    for name, value in PLACEHOLDERS.items():
        text = text.replace(f'!secret {name}', json.dumps(value))
    if '!secret' in text:
        sys.exit(f'checkout/{board}.yaml names a secret this tool has no stand-in for')
    text = text.replace('substitutions:\n', f'substitutions:\n  DEVICE_NAME: {NAME}\n  DEVICE_FRIENDLY_NAME: Tessera\n'
                                            '  SWIPE_PAGES_DEFAULT: "1"\n'
                        + ''.join(f'  {name}: {json.dumps(value)}\n' for name, value in parts.items()), 1)
    text += '\nsmart_display:\n  passport: true\n'
    if 'camera_sensor' not in shape.get('features', []):
        return text, []
    repo, folder, commit, manifest = camera(branch)
    chosen = camera_parts(set(shape['features']), manifest)
    files = ''.join(f'      - path: {folder}/{name}\n' for name in ['plugin.yaml', *(part['file'] for part in chosen)])
    text = text.replace('packages:\n', f'packages:\n  plugin_{CAMERA}:\n    url: {repo}\n    ref: {commit}\n    refresh: never\n'
                                       f'    files:\n{files}', 1)
    text = text.replace('external_components:\n', f'external_components:\n  - source:\n      type: git\n      url: {repo}\n'
                                                  f'      ref: {commit}\n      path: {folder}/components\n    refresh: never\n', 1)
    return text, [{'id': CAMERA, 'version': str(manifest['version']), 'ref': commit, 'parts': [part['id'] for part in chosen]}]


def revisions(data, chip):
    """[lowest, highest] silicon revision the bootloader in this image runs on (its header, esp_image_header_t)."""
    return list(struct.unpack_from('<HH', data, BOOTLOADERS[chip] + 15))


def build(args):
    text, plugins = profile(args.board, args.branch)
    WORK.mkdir(exist_ok=True)
    source = WORK / f'{args.board}.yaml'
    source.write_text(text)
    data_dir = Path(os.environ.get('ESPHOME_DATA_DIR', WORK / f'esphome-{args.board}'))
    subprocess.run([args.esphome, 'compile', str(source)], check=True, env={**os.environ, 'ESPHOME_DATA_DIR': str(data_dir)})
    data = next(iter(sorted((data_dir / 'build' / NAME).rglob('firmware.factory.bin')))).read_bytes()
    check(data)
    args.out.mkdir(parents=True, exist_ok=True)
    packed = gzip.compress(data, 9, mtime=0)
    (args.out / f'{args.board}.bin.gz').write_bytes(packed)
    version = re.search(r'SCREEN_FIRMWARE_VERSION: "([^"]+)"', (REPO / 'packages/core.yaml').read_text()).group(1)
    shape = shapes()[variants()[args.board][0]]
    (args.out / f'{args.board}.json').write_text(json.dumps({
        'firmware': version, 'esphome': shape['esphome'], 'size': len(data), 'packed': len(packed),
        'sha256': hashlib.sha256(data).hexdigest(), 'revisions': revisions(data, shape['chip']),
        'languages': languages(), 'plugins': plugins}, indent=2) + '\n')
    print(f'{args.board}: {len(data)} bytes, {len(packed)} gzipped, plugins {[p["id"] for p in plugins]}')


def read_manifest(path):
    return json.loads(path.read_text()) if path and path.is_file() else {}


def ready(previous, ref, commit):
    """The boards of a release that are built already, at this very commit: made before its tag (tools/release.py
    prebuilt), they are not made again when the tag comes, nor when only another board failed. On dev everything is."""
    if not RELEASE.fullmatch(ref) or (previous.get('ref'), previous.get('commit')) != (ref, commit):
        return set()
    return {board for board, entry in previous['boards'].items() if entry.get('state') == 'ready' and entry.get('file')}


def left(previous, ref, commit):
    """The boards still to build for this ref at this commit."""
    done = ready(previous, ref, commit)
    return [board for board in variants() if board not in done]


def manifest(args):
    """A board that failed keeps the firmware it had under this ref on dev, which moves on. A release is one commit: what
    another commit made under its name before it was out does not count."""
    previous = read_manifest(args.previous)
    if previous.get('ref') != args.ref or RELEASE.fullmatch(args.ref) and previous.get('commit') != args.commit:
        previous = {}
    done = ready(previous, args.ref, args.commit)
    out = {'format': 1, 'ref': args.ref, 'commit': args.commit, 'at': int(time.time()), 'boards': {}}
    for board in variants():
        entry = dict((previous.get('boards') or {}).get(board) or {})
        built = args.built / f'{board}.json' if args.built else None
        made = bool(built and built.is_file())
        if made:
            entry = {**json.loads(built.read_text()), 'file': f'{args.ref}-{args.commit[:9]}-{board}.bin.gz'}
        out['boards'][board] = {**entry, 'state': 'ready' if made or board in done else 'building' if args.building else 'failed'}
    args.out.write_text(json.dumps(out, indent=2) + '\n')


RELEASE = re.compile(r'screens-v(\d+)\.(\d+)\.(\d+)')
KEEP_RELEASES = 3


def stale(names, manifests):
    """The files on the release nothing asks for any more: firmware of this ref that neither its new manifest nor the
    one before it names (an app keeps a manifest for minutes), and everything of a release older than the last few."""
    refs = {manifest['ref'] for manifest in manifests}
    named = {entry.get('file') for manifest in manifests for entry in manifest['boards'].values()}
    releases = sorted({tuple(map(int, found.groups())) for name in names if (found := RELEASE.match(name))}, reverse=True)
    old = set(releases[KEEP_RELEASES:])
    out = []
    for name in names:
        found = RELEASE.match(name)
        of_ref = any(name.startswith(f'{ref}-') for ref in refs)
        if (found and tuple(map(int, found.groups())) in old) or (of_ref and name.endswith('.bin.gz') and name not in named):
            out.append(name)
    return out


def print_stale(args):
    manifests = [json.loads(path.read_text()) for path in args.manifests if path.is_file()]
    for name in stale([line.strip() for line in sys.stdin if line.strip()], manifests):
        print(name)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(required=True)
    one = commands.add_parser('build')
    one.add_argument('board', choices=variants(), metavar='BOARD')
    one.add_argument('out', type=Path)
    one.add_argument('--branch', default='main', choices=('main', 'dev'))
    one.add_argument('--esphome', default='esphome')
    one.set_defaults(run=build)
    all_ = commands.add_parser('manifest')
    all_.add_argument('ref')
    all_.add_argument('commit')
    all_.add_argument('out', type=Path)
    all_.add_argument('--previous', type=Path)
    all_.add_argument('--built', type=Path)
    all_.add_argument('--building', action='store_true')
    all_.set_defaults(run=manifest)
    old = commands.add_parser('stale')
    old.add_argument('manifests', type=Path, nargs='+')
    old.set_defaults(run=print_stale)
    todo = commands.add_parser('boards')
    todo.add_argument('--ref', default='')
    todo.add_argument('--commit', default='')
    todo.add_argument('--previous', type=Path)
    todo.set_defaults(run=lambda args: print(json.dumps(left(read_manifest(args.previous), args.ref, args.commit))))
    args = parser.parse_args()
    args.run(args)


def check(data):
    """The passport's place in the image is free: ESPHome's table names no partition there and nothing was written."""
    passport.room(data)


if __name__ == '__main__':
    main()
