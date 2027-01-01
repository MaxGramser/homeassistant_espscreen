"""Pack what the app builds a plugin's module with on someone's own machine (docs/EMULATOR_ARCHITECTURE.md, "Drawing a
plugin on this machine"): the pinned Emscripten without what a module never needs, and the headers of LVGL and
ArduinoJson. The whole of it is 2 GB on the disk; this is a seventh of that, and one download.

    python3 tools/draw_tools.py pack <emsdk folder> <out folder>     (Linux, the machine the package is for)
    python3 tools/draw_tools.py try <package> <plugin folder> <file.wasm> --node <node>     (builds with the package alone)

Node is not in it: the app has its own (screen_manager/app/node_runtime.py) and names it in DRAW_NODE. The package is the
same file for the same input (names in order, no times, no owners), so its SHA-256 says what it is made of.
.github/workflows/draw-tools.yml makes it, proves that it builds the same modules as the whole Emscripten and publishes it;
screen_manager/app/draw_tools.py pins it.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'web/wasm'))
import toolchain  # noqa: E402

# Of Emscripten's folder: the compiler, the linker and what emcc runs after it, and emcc with what it reads.
PROGRAMS = ('clang', 'clang++', 'lld', 'wasm-ld', 'wasm-opt', 'wasm-emscripten-finalize', 'llvm-objcopy', 'llvm-ar', 'llvm-nm')
FOLDERS = ('upstream/lib/clang', 'upstream/emscripten/tools', 'upstream/emscripten/src', 'upstream/emscripten/third_party',
           'upstream/emscripten/cache/sysroot/include')
FILES = ('upstream/.emsdk_version', 'upstream/emscripten/cache/sysroot_install.stamp')
TOP = ('*.py', 'em++', 'emcc', 'emscripten-version.txt', 'LICENSE', 'AUTHORS')
LEFT_OUT = ('__pycache__', 'node_modules', 'tests')
CONFIG = '''import os
here = os.path.dirname(os.environ['EM_CONFIG'])
LLVM_ROOT = here + '/upstream/bin'
BINARYEN_ROOT = here + '/upstream'
NODE_JS = os.environ.get('DRAW_NODE', 'node')
FROZEN_CACHE = True
'''


def chosen(sdk):
    """{name in the package: file} of everything that goes in; a link (clang++ is clang) stays a link."""
    found = {}

    def take(path, base=sdk, at=''):
        found[at + str(path.relative_to(base))] = path
        if path.is_symlink():   # what it names comes along
            target = path.parent / os.readlink(path)
            if target.is_symlink() or target.is_file():
                take(target, base, at)

    for name in PROGRAMS:
        take(sdk / 'upstream/bin' / name)
    for path in [*(sdk / name for name in FILES), *(p for pattern in TOP for p in (sdk / 'upstream/emscripten').glob(pattern))]:
        if path.is_file():
            take(path)
    for folder in FOLDERS:
        for path in (sdk / folder).rglob('*'):
            if (path.is_file() or path.is_symlink()) and not set(LEFT_OUT) & set(path.relative_to(sdk).parts):
                take(path)
    for library in (toolchain.lvgl(), toolchain.arduino_json()):
        for path in library.rglob('*'):
            if path.is_file() and path.suffix in ('.h', '.hpp') or path.name.upper().startswith(('LICENCE', 'LICENSE')):
                if not {'tests', 'examples', 'demos', 'docs', 'extras'} & set(path.relative_to(library).parts):
                    take(path, library.parent, 'cache/')
    return found


def pack(sdk, out):
    toolchain.prepare()
    found, name = chosen(sdk), f'draw-tools-{toolchain.package()}'
    folder = out / name
    shutil.rmtree(folder, ignore_errors=True)
    for to, path in found.items():
        (folder / to).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, folder / to, follow_symlinks=False)
    (folder / '.emscripten').write_text(CONFIG)
    archive = out / f'{name}-{os.uname().machine}.tar.xz'

    def plain(info):
        info.mtime, info.uid, info.gid, info.uname, info.gname = 0, 0, 0, '', ''
        return info
    with tarfile.open(archive, 'w:xz', preset=6) as packed:
        for path in sorted(folder.rglob('*')):
            packed.add(path, path.relative_to(folder), recursive=False, filter=plain)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    archive = archive.rename(out / f'{name}-{os.uname().machine}-{digest[:12]}.tar.xz')   # a name of its own, for good
    size = sum(path.lstat().st_size for path in folder.rglob('*') if path.is_file() and not path.is_symlink())
    print(f'{archive.name}: {archive.stat().st_size} bytes, sha256 {digest}, '
          f'{len(found)} files, {size} bytes unpacked')
    return folder


def attempt(archive, plugin, made, node):
    """Build a module as the app does, with the package and nothing else of Emscripten: the app's own environment."""
    sys.path.insert(0, str(ROOT / 'screen_manager/app'))
    import draw_tools
    with tempfile.TemporaryDirectory() as folder:
        tools = draw_tools.DrawTools(folder)
        tools.folder.mkdir()
        tools.unpack(archive)
        work = Path(folder) / 'work'
        work.mkdir()
        subprocess.run([sys.executable, str(ROOT / 'web/wasm/build_plugin.py'), str(plugin), '--out', str(made)], check=True,
                       env=tools.environment(str(node), work))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    commands = parser.add_subparsers(dest='command', required=True)
    packs, tries = commands.add_parser('pack'), commands.add_parser('try')
    for name in ('sdk', 'out'):
        packs.add_argument(name, type=Path)
    for name in ('archive', 'plugin', 'made'):
        tries.add_argument(name, type=Path)
    tries.add_argument('--node', type=Path, required=True)
    asked = parser.parse_args()
    if asked.command == 'pack':
        pack(asked.sdk.resolve(), asked.out.resolve())
    else:
        attempt(asked.archive.resolve(), asked.plugin.resolve(), asked.made.resolve(), asked.node.resolve())
