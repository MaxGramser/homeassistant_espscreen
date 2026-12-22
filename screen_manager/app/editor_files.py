"""The editor as it is built into this app: the Vite build of web/ (npm run build writes it into static/)."""
from pathlib import Path
import re

STATIC = Path(__file__).parent / 'static'


def editor_bundle(static=STATIC):
    """The editor's script this app serves, as its index.html names it (`index-<hash>.js`, a new name for every build
    of the editor), or None without a built editor."""
    try:
        found = re.search(r'assets/(index-[A-Za-z0-9_-]+\.js)', (static / 'index.html').read_text())
    except OSError:
        return None
    return found.group(1) if found else None


EDITOR_BUNDLE = editor_bundle()
