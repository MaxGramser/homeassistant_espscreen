#!/usr/bin/env python3
"""Build one board's prebuilt firmware (docs/PREBUILT.md, .github/workflows/prebuilt.yml).

    python3 tools/prebuilt.py BOARD OUT_DIR [--plugins DIR] [--esphome PROGRAM]

One firmware for every screen of a board: this checkout's packages and components, `smart_display: passport: true`, and
placeholders for everything that is one screen's own, which its passport replaces at the start (passport.h). A board with a
camera sensor gets the plugin Screen camera, from DIR: a checkout of the plugins repository.

Leaves OUT_DIR/<board>.bin (the whole flash image, gzipped as <board>.bin.gz) and OUT_DIR/<board>.json, what the app
needs to know of it (screen_manager/app/prebuilt.py).
"""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

import yaml

REPO = Path(__file__).resolve().parents[1]
WORK = REPO / '.prebuilt'
CAMERA = 'screen_camera'
# The build's stand-ins. Anyone can read them here, so a screen never runs on them: without a passport the firmware takes
# random keys and no network (passport.cpp).
PLACEHOLDERS = {'api_encryption_key': 'VGVzc2VyYSBwcmVidWlsdCBmaXJtd2FyZSBrZXkhISE=', 'ota_password': 'tessera-prebuilt',
                'wifi_ssid': 'tessera-prebuilt', 'wifi_password': 'tessera-prebuilt', 'ap_password': 'tessera-prebuilt'}
NAME = 'tessera-prebuilt'


def shapes():
    return json.loads((REPO / 'screen_manager/app/boards.json').read_text())


def boards():
    """The boards with a prebuilt firmware: the ones the project recommends, whose flash has room for a passport."""
    return [key for key, shape in shapes().items()
            if shape.get('board') == key and shape['catalog'].get('recommended') and not shape.get('wide_slots')]


def camera_parts(features, manifest):
    """The parts a new screen takes with the plugin: those it proposes, on a board that has what they need."""
    return [part for part in manifest.get('parts') or [] if part.get('default') and set(part.get('features') or []) <= features]


def profile(board, plugins=None):
    """(the YAML of the build, the plugins in it as the app records them)."""
    shape = shapes()[board]
    text = (REPO / f'checkout/{board}.yaml').read_text()
    for name, value in PLACEHOLDERS.items():
        text = text.replace(f'!secret {name}', json.dumps(value))
    assert '!secret' not in text
    text = text.replace('substitutions:\n', f'substitutions:\n  DEVICE_NAME: {NAME}\n  DEVICE_FRIENDLY_NAME: Tessera\n'
                                            '  SWIPE_PAGES_DEFAULT: "1"\n', 1)
    text += '\nsmart_display:\n  passport: true\n'
    if 'camera_sensor' not in shape.get('features', []):
        return text, []
    if not plugins:
        sys.exit(f'{board} has a camera: name a checkout of the plugins repository with --plugins')
    folder = Path(plugins).resolve() / 'plugins' / CAMERA
    manifest = yaml.safe_load((folder / 'tessera-plugin.yaml').read_text())
    parts = camera_parts(set(shape['features']), manifest)
    includes = ''.join(f'  plugin_{name}: !include {path}\n' for name, path in
                       [(CAMERA, folder / 'plugin.yaml')] + [(f'{CAMERA}_{p["id"]}', folder / p['file']) for p in parts])
    text = text.replace('packages:\n', 'packages:\n' + includes, 1)
    text = text.replace('external_components:\n', 'external_components:\n  - source:\n      type: local\n'
                                                  f'      path: {folder / "components"}\n', 1)
    commit = subprocess.run(['git', '-C', str(folder), 'rev-parse', 'HEAD'], capture_output=True, text=True, check=True)
    return text, [{'id': CAMERA, 'version': str(manifest['version']), 'ref': commit.stdout.strip(),
                   'parts': [part['id'] for part in parts]}]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('board', choices=boards())
    parser.add_argument('out', type=Path)
    parser.add_argument('--plugins')
    parser.add_argument('--esphome', default='esphome')
    args = parser.parse_args()
    text, plugins = profile(args.board, args.plugins)
    WORK.mkdir(exist_ok=True)
    source = WORK / f'{args.board}.yaml'
    source.write_text(text)
    environment = {**os.environ, 'ESPHOME_DATA_DIR': os.environ.get('ESPHOME_DATA_DIR', str(WORK / 'esphome'))}
    subprocess.run([args.esphome, 'compile', str(source)], check=True, env=environment)
    built = Path(environment['ESPHOME_DATA_DIR']) / 'build' / NAME
    image = next(path for path in sorted(built.rglob('firmware.factory.bin')))
    data = image.read_bytes()
    check(data)
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / f'{args.board}.bin').write_bytes(data)
    packed = gzip.compress(data, 9, mtime=0)
    (args.out / f'{args.board}.bin.gz').write_bytes(packed)
    version = re.search(r'SCREEN_FIRMWARE_VERSION: "([^"]+)"', (REPO / 'packages/core.yaml').read_text()).group(1)
    shape = shapes()[args.board]
    (args.out / f'{args.board}.json').write_text(json.dumps({
        'board': args.board, 'firmware': version, 'esphome': shape['esphome'], 'size': len(data),
        'sha256': hashlib.sha256(data).hexdigest(), 'plugins': plugins}, indent=2) + '\n')
    shutil.copy(source, args.out / f'{args.board}.yaml')
    print(f'{args.board}: {len(data)} bytes, {len(packed)} gzipped, plugins {[p["id"] for p in plugins]}')


def check(data):
    """The passport's place in the image is free: ESPHome's table names no partition there and nothing was written."""
    sys.path.insert(0, str(REPO / 'screen_manager/app'))
    import passport
    passport.room(data)


if __name__ == '__main__':
    main()
