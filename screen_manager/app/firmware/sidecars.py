"""The files this app keeps beside a screen's YAML and attaches under its `packages:`: the owner's Override YAML and the
screen's plugins (docs/PLUGINS.md), and the board of a screen whose board someone added (docs/OWN_BOARDS.md).
tests/test_overrides.py, tests/test_plugins.py, tests/test_own_boards.py."""
import logging
import re

import yaml

import atomic
import chip_revision
from firmware.profile_yaml import mapping, read_yaml
from i18n import t

LOG = logging.getLogger('screen_manager')
ORDER_NOTE = '# Tessera: this board has Ethernet built in now and orders its networks itself (docs/ETHERNET.md).'
PROTECTED_KEYS = frozenset({'esphome', 'api', 'ota', 'wifi', 'packages', 'external_components', 'captive_portal'})
# LANGUAGE follows Settings -> Language & region (app 0.2.90), which writes it into the profile itself.
# LVGL_ROTATION follows the orientation chosen when the screen is made (app 0.2.107), written into the profile
# the same way, and the editor turns a screen later without a build (app 0.4.85, firmware 0.53.0+). A profile's own
# substitutions beat a package's, so an override that set it would quietly lose against a screen built standing up
# and quietly win on one built lying down. That is worse than being told, so it is refused here with its own
# sentence rather than the general "these stay managed" one: people were told to override display settings (GitHub
# #12 and #15), and the sentence has to say where the choice lives now.
# CHIP_REVISION is read from the chip itself and written into the profile before each build (chip_revision.py).
PROTECTED_SUBSTITUTIONS = frozenset({'DEVICE_NAME', 'DEVICE_FRIENDLY_NAME', 'SCREEN_FIRMWARE_VERSION', 'LANGUAGE',
                                     'LVGL_ROTATION', chip_revision.KEY})


def attaches(text, key, filename):
    """Whether a screen's YAML has `key: !include filename`."""
    return bool(re.search(rf'(?m)^\s*{key}:\s*!include\s+{re.escape(filename)}\s*$', text))


def refuse(key, **words):
    raise ValueError(t(f'addon.errors.firmware.{key}', **words))


def valid_override(content, most):
    """An Override YAML of at most `most` bytes as it is written, ending in a line's end; ValueError with what is wrong."""
    if not isinstance(content, str):
        refuse('yaml_needed')
    if len(content.encode('utf8')) > most:
        refuse('override_too_large')
    content = content if content.strip() else '{}\n'
    try:
        parsed = read_yaml(content)
    except yaml.YAMLError as error:
        # PyYAML's own description of the problem stays in English.
        problem, mark = getattr(error, 'problem', None) or t('addon.errors.firmware.invalid_yaml'), getattr(error, 'problem_mark', None)
        if mark:
            raise ValueError(t('addon.errors.firmware.yaml_error_line', line=mark.line + 1, problem=problem)) from error
        raise ValueError(t('addon.errors.firmware.yaml_error', problem=problem)) from error
    if not isinstance(parsed, dict):
        refuse('override_object')
    if managed := sorted(set(parsed) & PROTECTED_KEYS):
        refuse('sections_managed', names=', '.join(managed))
    substitutions = mapping(parsed, 'substitutions')
    # The one people are most likely to have written themselves gets the sentence that says where it went.
    if 'LVGL_ROTATION' in substitutions:
        refuse('orientation_managed')
    if managed := sorted(set(substitutions) & PROTECTED_SUBSTITUTIONS):
        refuse('substitutions_managed', names=', '.join(managed))
    return content if content.endswith('\n') else content + '\n'


def without_network_order(text):
    """An Override YAML with its `network: priority:` turned into a comment, for a board that has Ethernet built in. Its
    owner had to add Ethernet there before (GitHub #497), and ESPHome adds a list to a list: both orders together name
    every network twice, which stops the build. The `ethernet:` beside it says the same as the board and stays.
    ValueError for one written another way than in lines of their own."""
    network = (read_yaml(text) or {}).get('network')
    if not isinstance(network, dict) or 'priority' not in network:
        return text
    out, inside, order = [], False, None
    for line in text.splitlines():
        indent = len(line) - len(line.lstrip())
        words = line.strip()
        if words and not indent and not words.startswith('#'):
            inside, order = words.startswith('network:'), None
            if inside:
                # `network:` itself stays only where it holds something else.
                out += [ORDER_NOTE, line if set(network) - {'priority'} else f'# {line}']
                continue
        elif inside and words:
            if words.startswith('priority:'):
                order = indent
            elif order is not None and not (indent > order or indent == order and words.startswith('-')):
                order = None
            if order is not None:
                line = f'# {line}'
        out.append(line)
    changed = '\n'.join(out) + '\n'
    now = read_yaml(changed) or {}
    if 'priority' in (now.get('network') or {}):
        raise ValueError('`network: priority:` is not in lines of its own')
    return changed if now else '{}\n' + changed


class Sidecars:
    """A trait of Firmware."""

    def _attach(self, profile, key, filename):
        """`key: !include filename` at the end of the profile's top-level `packages:`, written once."""
        text = profile.read_text()
        if attaches(text, key, filename):
            return
        if re.search(rf'(?m)^\s*{key}\s*:', text):
            raise ValueError(t('addon.errors.plugins.other_include' if key == 'tessera_plugins' else 'addon.errors.firmware.other_include'))
        try:
            data = read_yaml(text)
        except yaml.YAMLError as error:
            raise ValueError(t('addon.errors.firmware.profile_invalid')) from error
        packages = data.get('packages') if isinstance(data, dict) else None
        top = re.search(r'(?m)^packages:\s*\n', text)
        if not isinstance(packages, dict) or not top:
            refuse('no_packages')
        next_top = re.search(r'(?m)^[^\s#][^\n]*\n', text[top.end():])
        if not next_top and not text.endswith('\n'):
            text += '\n'
        end = top.end() + next_top.start() if next_top else len(text)
        # Right under the block's last line, before the blank lines that close it.
        while end > top.end() and text[:end].endswith('\n\n'):
            end -= 1
        atomic.write_text(profile, text[:end] + f'  {key}: !include {filename}\n' + text[end:])
        self._names.pop(profile.name, None)

    # ----- The owner's Override YAML

    def override(self, name):
        profile, path = self.sidecar(name, self.OVERRIDE_SUFFIX)
        return {'file': profile.name, 'override_file': path.name,
                'attached': attaches(profile.read_text(), 'local_overrides', path.name),
                'exists': path.exists(), 'content': path.read_text() if path.exists() else '{}\n'}

    def restore_override(self, name):
        """Write an empty Override YAML when the screen's YAML includes one that isn't there. True when it wrote it."""
        profile, path = self.sidecar(name, self.OVERRIDE_SUFFIX)
        if path.exists() or not attaches(profile.read_text(), 'local_overrides', path.name):
            return False
        atomic.write_text(path, '{}\n')
        LOG.info('%s included %s, which was gone: wrote it again, empty', profile.name, path.name)
        return True

    def drop_network_order(self, name):
        """Take `network: priority:` out of the Override YAML of a board that has Ethernet built in (without_network_order).
        True when it changed the file."""
        profile, path = self.sidecar(name, self.OVERRIDE_SUFFIX)
        if not path.is_file() or not attaches(profile.read_text(), 'local_overrides', path.name):
            return False
        text = path.read_text()
        changed = without_network_order(text)
        if changed == text:
            return False
        atomic.write_text(path, changed)
        LOG.info("%s: its order of networks is the board's now, and a comment here", path.name)
        return True

    def has_override(self, name):
        """Whether someone wrote lines of their own in a screen's Override YAML; New screen leaves it empty."""
        try:
            _, path = self.sidecar(name, self.OVERRIDE_SUFFIX)
            return path.is_file() and path.read_text().strip() not in ('', '{}')
        except (OSError, ValueError):
            return False

    def save_override(self, name, content):
        profile, path = self.sidecar(name, self.OVERRIDE_SUFFIX)
        content = valid_override(content, self.OVERRIDE_LIMIT)
        # A substitution the screen's own YAML sets wins over the override's, which is a package: a choice made under
        # New screen (a CYD's display controller, app 0.2.129) would quietly beat the same line here. Said instead.
        own = mapping(read_yaml(profile.read_text()), 'substitutions')
        if clash := sorted(set(mapping(read_yaml(content), 'substitutions')) & set(own)):
            refuse('substitutions_in_profile', names=', '.join(clash))
        # The sidecar first: a profile must never include a file that isn't there.
        atomic.write_text(path, content)
        self.quick.pop(profile.name, None)   # an override goes into a build of its own only (docs/PREBUILT.md)
        self._attach(profile, 'local_overrides', path.name)
        return self.override(profile.name)

    # ----- Its plugins

    def plugins_file(self, name):
        """The plugins file of a screen and whether its YAML attaches it (docs/PLUGINS.md)."""
        profile, path = self.sidecar(name, self.PLUGINS_SUFFIX)
        return {'file': profile.name, 'plugins_file': path.name,
                'attached': attaches(profile.read_text(), 'tessera_plugins', path.name),
                'exists': path.exists(), 'content': path.read_text() if path.exists() else ''}

    def save_plugins(self, name, content):
        """Write the screen's plugins file (plugins.sidecar), then attach it: never an include of a missing file."""
        profile, path = self.sidecar(name, self.PLUGINS_SUFFIX)
        if not isinstance(content, str) or len(content.encode()) > self.PLUGINS_LIMIT:
            raise ValueError(t('addon.errors.plugins.file'))
        try:
            parsed = read_yaml(content)
        except yaml.YAMLError as error:
            raise ValueError(t('addon.errors.plugins.file')) from error
        if not isinstance(parsed, dict) or set(parsed) - {'packages', 'external_components', 'font'}:
            raise ValueError(t('addon.errors.plugins.file'))
        atomic.write_text(path, content)
        self._attach(profile, 'tessera_plugins', path.name)
        return self.plugins_file(profile.name)

    # ----- Its board, when someone added that themselves

    def board_line(self, name):
        """The first line of a screen's board file, which says which one it is (own_boards.OwnBoards.screen_file)."""
        _, path = self.sidecar(name, self.BOARD_SUFFIX)
        return path.read_text().split('\n', 1)[0] if path.is_file() else ''

    def save_board(self, name, key):
        """The board file as it is kept now, for the screen's next build; its YAML includes it since it was made."""
        _, path = self.sidecar(name, self.BOARD_SUFFIX)
        atomic.write_text(path, self.own_board(key))
