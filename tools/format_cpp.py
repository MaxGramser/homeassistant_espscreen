"""Lay out the firmware's C++ (.clang-format): `tools/format_cpp.py` writes it, `--check` says what is not laid out.

It moves white space and wraps a comment that is too long: an include and a text stay as they are written, and the compiler
sees the same tokens. Run it before a commit that changes components/smart_display; tools/check.sh holds it. Two steps:
clang-format, of one pinned version (another one lays the same rules out differently), and a blank line after every
function and type of more than one line. .clang-format-ignore names the files that are left alone, and why.
"""
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT / 'components/smart_display'
VERSION = '21.1.2'


def tool():
    """The pinned clang-format, as a command, or None where neither it nor uvx is there to fetch it."""
    own = shutil.which('clang-format')
    if own and f'version {VERSION}' in subprocess.run([own, '--version'], capture_output=True, text=True).stdout:
        return [own]
    return ['uvx', '--from', f'clang-format=={VERSION}', 'clang-format'] if shutil.which('uvx') else None


def files():
    left = {line.strip() for line in (ROOT / '.clang-format-ignore').read_text().splitlines() if line and line[0] != '#'}
    return [path for path in sorted(FOLDER.iterdir())
            if path.suffix in ('.h', '.cpp') and str(path.relative_to(ROOT)) not in left]


def spaced(text):
    return re.sub(r'^(\};?)\n(?=[^\n}#])', r'\1\n\n', text, flags=re.M)


def laid_out(command, path):
    """The file as it should be: laid out until a further round changes nothing (a few files take a second one)."""
    text = path.read_text()
    for _ in range(4):
        done = subprocess.run([*command, '--style=file', f'--assume-filename={path}'], input=text, check=True,
                              capture_output=True, text=True, cwd=ROOT)
        before, text = text, spaced(done.stdout)
        if text == before:
            break
    return text


def main():
    command = tool()
    if not command:
        sys.exit(f'clang-format {VERSION} is not here: install uv (https://docs.astral.sh/uv/), which fetches it')
    changed = []
    for path in files():
        text = path.read_text()
        new = laid_out(command, path)
        if new == text:
            continue
        changed.append(path.relative_to(ROOT))
        if '--check' not in sys.argv:
            path.write_text(new)
    for path in changed:
        print(path)
    if '--check' in sys.argv and changed:
        sys.exit(f'{len(changed)} files are not laid out: python3 tools/format_cpp.py')


if __name__ == '__main__':
    main()
