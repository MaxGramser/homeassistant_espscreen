"""A plugin that is a theme (docs/PLUGINS.md, "A theme"): one file that says how a screen looks, and the fonts it names.

The file is a package of the screen's build, over the standard theme of its look, and is read here as well for what the
editor draws: the preview takes the theme's numbers and letters, and the glass around it its colours (docs/THEMES.md,
"In the editor").
"""
import asyncio
import hashlib
import json
import logging
import re
from pathlib import Path

import atomic
import plugin_manifest as pm
import theme_letters
import theming

LOG = logging.getLogger('plugins')
FOLDER = 'tessera-plugins'  # beside the screens' files: the plugins a maker works on (plugins.py)
# A font file: the largest that is still a font for a screen (every script of Noto Sans is half of it).
FONT_MAX = 2 * 1024 * 1024
# What the firmware's own code for a look adds that the standard theme leaves out, measured on the CYD with a theme that
# changes the parts, the tiles and the drawings.
DRAWING = 36 * 1024
FONT_STARTS = (b'\x00\x01\x00\x00', b'OTTO', b'true')
RAW = 'https://raw.githubusercontent.com/{place}/{ref}/{folder}'
# One pack of letters at a time: a large glass's takes seconds of a small computer.
drawing = asyncio.Lock()


class Look:
    """A theme's file, checked, and what is made of it. ManifestError for one that is no theme."""

    def __init__(self, entry, theme):
        self.entry = entry
        try:
            self.substitutions, self.block = theming.document(theme)
        except theming.ThemeError as error:
            raise pm.ManifestError(pm.THEME_FILE, str(error)) from error
        self.fonts = {weight: theming.OWN_FONT.fullmatch(name)[1]
                      for weight, name in theme_letters.fonts_named(self.substitutions).items()}
        self._view = None

    @property
    def draws(self):
        """Whether it brings a drawing of its own: C++, which runs on the screen."""
        return bool(self.block.get('own_drawings'))

    def package(self, folder):
        """(THEME_DIR, the lines of the package) for a screen's plugins file."""
        entry = self.entry
        if folder:
            base = f'../{FOLDER}/{entry.id}'
            return base, [f' !include {base}/{pm.THEME_FILE}']
        path = '' if entry.path in ('', '.') else entry.path.strip('/') + '/'
        place = entry.repo.split('github.com/', 1)[-1].rstrip('/').removesuffix('.git')
        return RAW.format(place=place, ref=entry.ref, folder=path).rstrip('/'), [
            '', f'    url: {entry.repo}', f'    ref: {entry.ref}  # {entry.id} {entry.version}', '    refresh: never',
            '    files:', f'      - path: {path}{pm.THEME_FILE}']

    def _fonts_mark(self):
        """What tells one version of its fonts from another: the commit, or the files of a folder somebody works in."""
        if self.entry.folder is None:
            return self.entry.ref
        marks = []
        for path in sorted(set(self.fonts.values())):
            try:
                stat = (Path(self.entry.folder) / path).stat()
                marks.append([path, stat.st_mtime_ns, stat.st_size])
            except OSError:
                marks.append([path])
        return marks

    def view(self):
        """For the editor: `key` names this theme as it is now, `live` is what the preview's firmware takes
        (theming.live), `letters` whether it has a font of its own, `colors` the roles it changes ([light, dark]),
        `states` the state colours, `corners` its shapes, for what the editor and the app draw around the firmware's own."""
        if self._view is None:
            theme, own = theming.read(self.block), theming.standard()
            known = json.dumps([self.substitutions, self.block, self._fonts_mark()], sort_keys=True)
            self._view = {
                'key': f'{self.entry.id}@{self.entry.version}-{hashlib.sha256(known.encode()).hexdigest()[:12]}',
                'live': theming.live(self.block, own), 'letters': bool(self.fonts),
                'colors': {name.upper(): list(value) for name, value in theme['colors'].items() if value != own['colors'][name]},
                'states': {name: value for name, value in theme['states'].items() if value != own['states'][name]},
                'corners': theme['corners']}
        return self._view


async def files(entry, keep, fetch):
    """{weight: its font file} of a theme, or None when one is missing. `keep`: the folder what came from GitHub stays in;
    `fetch(entry, path)`: its bytes from there."""
    found = {}
    for weight, name in entry.look.fonts.items():
        if entry.folder is not None:
            root = Path(entry.folder).resolve()
            path = (root / name).resolve()
            fine = path.is_relative_to(root) and path.is_file() and path.stat().st_size <= FONT_MAX
        else:
            path = Path(keep) / f'{entry.id}-{entry.ref}-{Path(name).name}'
            if not path.is_file():
                body = await fetch(entry, name)
                if not body or not body.startswith(FONT_STARTS):
                    return None
                await asyncio.to_thread(atomic.write_bytes, path, body)
            fine = True
        if not fine:
            LOG.info('Theme %s: the font %s is not there', entry.id, name)
            return None
        found[weight] = path
    return found


async def lacking(entry, keep, fetch):
    """The letters its fonts lack for the language of the screens, '' for none or where nobody can tell."""
    from drawn_text import SCRIPT_GLYPHS
    from i18n import screen_script
    if not entry.look.fonts:
        return ''
    found = await files(entry, keep, fetch)
    if found is None:
        return ''
    try:
        return await asyncio.to_thread(theme_letters.lacking, found, SCRIPT_GLYPHS.get(screen_script(), '')) or ''
    except Exception as error:  # FreeType's own errors: a file that is no font, which the build says as well
        LOG.info('Theme %s: its font was not read (%s)', entry.id, error)
        return ''


async def growth(entry, board, keep, fetch):
    """The bytes a theme adds to the firmware of one kind of board: what its manifest says, or what its letters and the
    drawing of a look come to when that is more. 0 for no theme and where nobody can tell."""
    if entry is None:
        return 0
    said, found = entry.manifest['flash_kb'] * 1024, await files(entry, keep, fetch) if entry.look.fonts else None
    if not found:
        return said
    try:
        letters = await asyncio.to_thread(theme_letters.growth, board, entry.look.substitutions, found)
        return max(said, (letters or 0) + DRAWING)
    except Exception as error:  # as above
        LOG.info('Theme %s: its letters were not measured (%s)', entry.id, error)
        return said


async def letters(entry, profile, keep, fetch):
    """The pack of its letters for one profile of the preview, kept once made; None when there is none."""
    if not entry.look.fonts or not re.fullmatch(r'[a-z0-9_]{1,40}', profile):
        return None
    keep, key = Path(keep), re.sub(r'[^a-z0-9_.-]', '-', entry.look.view()['key'])
    path = keep / f'{key}.{profile}.letters'
    async with drawing:
        try:
            return await asyncio.to_thread(path.read_bytes)
        except OSError:
            pass
        found = await files(entry, keep, fetch)
        if not found:
            return None
        try:
            made = await asyncio.to_thread(theme_letters.pack, profile, entry.look.substitutions, found)
        except Exception as error:
            LOG.warning('Theme %s: its letters could not be drawn (%s)', entry.id, error)
            return None
        if made:
            # What an earlier version of this theme left goes.
            for old in keep.glob(f'{entry.id}-*.letters'):
                if not old.name.startswith(key):
                    old.unlink(missing_ok=True)
            await asyncio.to_thread(atomic.write_bytes, path, made)
        return made
