"""The icons a screen takes on top of the fixed set (docs/ICONS.md).

Icons are compiled into a screen's firmware, so an icon of its own means a build. Per screen this keeps three lists of
names: `chosen` (what the person wants), `written` (what the screen's plugins file says, so what its next build brings)
and `built` (what went onto the screen). What a screen is sent follows `built` (tile_icons.carrying); until a build is
done a chosen icon shows as `auto`, and a build that fails puts the file back to `built`.

Beside them go the icons this screen's pages show large (large_icons.py), which nobody has to pick: every build brings
those of the layout of that moment (`large_written`), and `large_built` is what went onto the screen, missing for a
firmware this app has not built yet.

The icons travel in the screen's plugins file (Plugins.sidecar): its own as an `!extend` of the three fonts of
packages/core.yaml whose list they join, the large ones as the substitution LARGE_ICONS, which packages from before it
read past. An icon the fixed set has must never be in that list, ESPHome stops at a glyph it finds twice, so
the file is written again before every build (`before_build`): a release can move an icon into the set.
"""
import json
import logging
import threading
from pathlib import Path

import atomic
import core
import large_icons
import tile_icons
from build_queue import Round
from i18n import t

LOG = logging.getLogger('screen_manager')
VERSION = 1
# A firmware that says this holds only the large icons its build was given (packages/core.yaml).
LARGE_FEATURE = 'large_icons'
# The fonts a screen's icons join: the ones that carry the whole fixed set (a card's icon, the small one of a small card
# and of the top bar, the watch's). The big one takes only what the screen shows large.
FONTS = ('materialdesign_icons', 'materialdesign_icons_mini', 'watch_icon')
LISTS = ('chosen', 'written', 'built')
LARGE = ('large_written', 'large_built')
SUGGESTED = 40


class ScreenIcons:
    def __init__(self, manager, data_dir):
        self.manager = manager
        self.path = Path(data_dir) / 'screen_icons.json'
        self.lock = threading.RLock()
        try:
            data = json.loads(self.path.read_text())
        except (OSError, ValueError):
            data = {}
        self.screens = data.get('screens') if isinstance(data, dict) and isinstance(data.get('screens'), dict) else {}

    def save(self):
        with self.lock:
            atomic.write_text(self.path, json.dumps({'version': VERSION, 'screens': self.screens}, separators=(',', ':')), 0o644)

    # ---- what a screen has ----
    def record(self, inbox):
        entry = self.screens.get(inbox) or {}
        return {key: [name for name in entry.get(key) or [] if isinstance(name, str)] for key in LISTS + LARGE
                if key in LISTS or key in entry}

    def _put(self, inbox, record):
        with self.lock:
            if any(record.values()) or 'large_built' in record:
                self.screens[inbox] = record
            else:
                self.screens.pop(inbox, None)
            self.save()

    @staticmethod
    def beyond_set(names):
        """These names in order, without the fixed set's and the names no icon has: what a build has to add."""
        table = tile_icons.mdi()
        return list(dict.fromkeys(name for name in names if name not in tile_icons.GLYPHS and name in table))

    def on_screen(self, inbox):
        """{name: codepoint} of the icons of its own this screen's firmware has."""
        entry = self.screens.get(inbox)
        if not entry:
            return {}
        table = tile_icons.mdi()
        return {name: table[name][0] for name in self.beyond_set(entry.get('built') or [])}

    def room(self, screen):
        """How many icons of its own this screen may have: none on a board with 4 MB of flash, or one this app has no shape of."""
        board = core.SHAPES.get(core.board_of(screen)) if isinstance(screen, dict) else None
        return tile_icons.room() if board and board.get('own_icons') else 0

    def large_wanted(self, inbox, written=()):
        """The icons this screen's saved pages show large, as far as its firmware can have them: the fixed set's and those of
        its own its next build brings (`written`). None on a board without room."""
        if not self.room(self.manager.screen(inbox)):
            return []
        states = self.manager.ha.states or {}
        names = large_icons.wanted(self.manager.layout_tiles(inbox), states, self.manager.registry_index())
        if not states:
            # Home Assistant has not told its icons yet: what the screen has now stays.
            names = list(dict.fromkeys([*names, *self.record(inbox).get('large_built', ())]))
        return [name for name in names if name in tile_icons.GLYPHS or name in written]

    def large_on_screen(self, inbox):
        """The icons this screen's firmware can draw large. None when that is not known: one from before 0.79.0, which had
        the whole fixed set large, or a screen that is off and was never built by this app."""
        record = self.record(inbox)
        said = getattr(self.manager.page_senders.get(inbox), 'features', None) or ()
        if 'large_built' not in record and LARGE_FEATURE not in said:
            return None
        return [*tile_icons.BIG_GLYPHS, *record.get('large_built', ())]

    def large_waiting(self, inbox):
        """The icons someone set to large that the screen still draws in the usual size: they wait for a build."""
        has, record = self.large_on_screen(inbox), self.record(inbox)
        if has is None or not self.room(self.manager.screen(inbox)):
            return []
        return [name for name in large_icons.asked(self.manager.layout_tiles(inbox))
                if name not in has and (name in tile_icons.GLYPHS or name in record['chosen'])]

    def large_lines(self, inbox):
        """The `substitutions:` part of this screen's plugins file; nothing for a screen that shows nothing large."""
        names = large_icons.beyond_font(self.record(inbox).get('large_written') or [])
        table = tile_icons.mdi()
        glyphs = ''.join(f'\\U000{table[name][0]}' for name in names)
        return ['substitutions:', f'  LARGE_ICONS: "{glyphs}"'] if glyphs else []

    def font_lines(self, inbox):
        """The `font:` part of this screen's plugins file; nothing for a screen without icons of its own, whose build stays
        as it was. A font leaves out the icons the board's own packages already give it (boards.json `added_icons`: a
        call's keys on a board with sound), which the screen then has from there."""
        names = self.beyond_set(self.record(inbox)['written'])
        if not names:
            return []
        table = tile_icons.mdi()
        screen = self.manager.screen(inbox)
        board = core.SHAPES.get(core.board_of(screen)) if isinstance(screen, dict) else None
        has = (board or {}).get('added_icons') or {}
        lines, shared = ['font:'], False
        for font in FONTS:
            mine = [name for name in names if table[name][0].upper() not in has.get(font, ())]
            if not mine:
                continue
            lines.append(f'  - id: !extend {font}')
            if mine != names:
                lines.append('    glyphs:')
                lines += [f'      - "\\U000{table[name][0]}" # {name}' for name in mine]
            elif shared:
                lines.append('    glyphs: *own_icons')
            else:
                shared = True
                lines.append('    glyphs: &own_icons')
                lines += [f'      - "\\U000{table[name][0]}" # {name}' for name in names]
        return lines if len(lines) > 1 else []

    # ---- the editor ----
    def view(self, inbox):
        screen = self.manager.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        inbox = screen['id']
        record, table = self.record(inbox), tile_icons.mdi()
        chosen, built = self.beyond_set(record['chosen']), self.beyond_set(record['built'])
        builds = self.manager.build_queue.on_the_way(screen=inbox)
        own_yaml = not self.manager.updates.resolve(screen)[0]
        icons = {name: table[name] for name in dict.fromkeys(chosen + built)}
        return {'room': self.room(screen), 'most': tile_icons.MOST_ICONS, 'fixed': len(tile_icons.GLYPHS), 'chosen': chosen, 'built': built,
                'waiting': [name for name in chosen if name not in built], 'leaving': [name for name in built if name not in chosen],
                'large': self.large_on_screen(inbox),
                'large_waiting': self.large_waiting(inbox),
                'building': any(build.icons for build in builds), 'own_yaml': own_yaml,
                'icons': icons, 'suggested': self.suggested(chosen)}

    def suggested(self, chosen):
        """The icons Home Assistant gives the entities of this house that this screen cannot draw: those on most entities first."""
        table, taken = tile_icons.mdi(), set(chosen) | set(tile_icons.GLYPHS)
        counts = {}
        for state in (getattr(self.manager.ha, 'states', None) or {}).values():
            icon = (state.get('attributes') or {}).get('icon') if isinstance(state, dict) else None
            if isinstance(icon, str) and icon.startswith('mdi:') and icon[4:] in table and icon[4:] not in taken:
                counts[icon[4:]] = counts.get(icon[4:], 0) + 1
        return sorted(counts, key=lambda name: (-counts[name], name))[:SUGGESTED]

    def choose(self, inbox, names):
        """The icons this screen should have; nothing is built yet."""
        screen = self.manager.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        if not isinstance(names, list) or not all(isinstance(name, str) for name in names):
            raise ValueError(t('addon.errors.icons.request'))
        wanted = self.beyond_set(names)
        room = self.room(screen)
        if len(wanted) > room:
            raise ValueError(t('addon.errors.icons.too_many', most=room))
        inbox = screen['id']
        self._put(inbox, {**self.record(inbox), 'chosen': wanted})
        return self.view(inbox)

    # ---- building ----
    def _write(self, inbox, record):
        self._put(inbox, record)
        self.manager.plugins.rewrite_sidecar(inbox)

    def apply(self, inbox, round=None):
        """Build this screen with the icons chosen for it, in the build line. {'queued': turn}, or for a screen built from
        its own YAML the file and the line to add ({'own_yaml': True, ...}), which counts as on the screen."""
        screen = self.manager.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        inbox = screen['id']
        profile, host = self.manager.updates.resolve(screen)
        record = self.record(inbox)
        wanted = self.beyond_set(record['chosen'])
        if not profile:
            large = self.large_wanted(inbox, wanted)
            self._put(inbox, {**record, 'written': wanted, 'built': wanted, 'large_written': large, 'large_built': large})
            return {'own_yaml': True, **self.manager.plugins.file_for(inbox)}
        if not host:
            raise ValueError(t('addon.errors.plugins.offline', screen=screen.get('name') or screen.get('node') or inbox))
        self._write(inbox, {**record, 'written': wanted, 'large_written': self.large_wanted(inbox, wanted)})
        line = self.manager.build_queue
        build = line.add('icons', profile, self._build, screen=inbox, target=host, round=round)
        if self._ended not in build.ends:
            build.ends.append(self._ended)
        self.manager.notify()
        return {'queued': line.place(build)}

    def apply_everywhere(self, inbox):
        """This screen's icons on every screen with room for them, each one a build, as one round: a build that fails ends
        the ones that still wait. A screen that is off is told apart and keeps its icons chosen."""
        source = self.manager.screen(inbox)
        if source is None:
            raise ValueError(t('addon.errors.not_paired'))
        wanted = self.beyond_set(self.record(source['id'])['chosen'])
        queued, off, own_yaml = [], [], []
        round = Round()
        for screen in self.manager.screens():
            if screen.get('virtual') or not self.room(screen):
                continue
            target = screen['id']
            self._put(target, {**self.record(target), 'chosen': wanted})
            if wanted == self.beyond_set(self.record(target)['built']):
                continue
            try:
                outcome = self.apply(target, round)
            except ValueError:
                off.append(screen.get('name') or target)
                continue
            (own_yaml if outcome.get('own_yaml') else queued).append(screen.get('name') or target)
        return {'queued': queued, 'off': off, 'own_yaml': own_yaml}

    async def _build(self, build):
        ok = await self.manager.build_queue.step({'file': build.file, 'action': 'install', 'target': build.target})
        return 'success' if ok else 'failed'

    def before_build(self, build):
        """Right before a build of a screen: what it brings is what the file says, and the file fits this app's fixed set.
        A build that was not asked for icons brings what the screen has, also when a restart left another list in the file.
        What the screen shows large follows its pages in every build."""
        inbox = self._screen_of(build)
        if not inbox or (inbox not in self.screens and not self.room(self.manager.screen(inbox))):
            return
        record = self.record(inbox)
        if not build.icons:
            record['written'] = record['built']
        record['large_written'] = self.large_wanted(inbox, record['written'])
        self._write(inbox, record)
        if self._ended not in build.ends:
            build.ends.append(self._ended)

    def _screen_of(self, build):
        """The screen a build is for: its own, or for one a person follows on the page (Firmware & USB) the paired screen
        with that YAML. None for a new screen, which has no pages yet."""
        if build.screen or not build.file:
            return build.screen
        return next((screen['id'] for screen in self.manager.screens()
                     if not screen.get('virtual') and self.manager.updates.resolve(screen)[0] == build.file), None)

    def _ended(self, build):
        """The firmware went on: the screen has what the file said. It did not: the file goes back to what the screen has."""
        inbox = self._screen_of(build)
        if not inbox:
            return
        record = self.record(inbox)
        if build.installed:
            self._put(inbox, {**record, 'built': self.beyond_set(record['written']), 'large_built': record.get('large_written', [])})
        else:
            self._write(inbox, {**record, 'written': record['built'], 'large_written': record.get('large_built', [])})
        self.manager.notify()

    def forget_screen(self, inbox):
        with self.lock:
            if self.screens.pop(inbox, None) is not None:
                self.save()

    def renamed(self, old, new):
        with self.lock:
            if old in self.screens:
                self.screens[new] = self.screens.pop(old)
                self.save()
