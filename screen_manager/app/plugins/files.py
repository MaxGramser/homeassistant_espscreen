"""The file that builds a screen's plugins into its firmware, `<name>.plugins.yaml`, with what a person filled in for
them."""
import json
from pathlib import Path

from i18n import t
from plugins.known import FOLDER


class Files:
    @staticmethod
    def variables(entry, record):
        """What a person filled in for a plugin on a screen, as its plugin.yaml takes it: {CALENDAR: "calendar.waste"}."""
        values = record.get('values') or {}
        return {item['id'].upper(): str(values[item['id']]) for item in entry.manifest['inputs']
                if item['kind'] != 'secret' and values.get(item['id'], '') not in ('', None)}

    def sidecar(self, inbox, records=None, screen=None):
        """The text of `<name>.plugins.yaml` for this screen's records (or the ones it is about to have). A plugin whose
        first build failed is left out, so the screen's next build (an update of the core) does not fail on it."""
        packages, components = [], []
        records = [r for r in (self.store.of(inbox) if records is None else records) if r.get('state') != 'failed']
        # `screen`: one that is still being made (start_with), which has a board and no inbox yet.
        screen = screen or self.screen_of(inbox) or {'id': inbox}
        have = self.features_on(screen, records)
        for record in records:
            entry = self.entry_for(record)
            # A release the index blocks is left out of the next build (drop_blocked); the editor says why. So is one that
            # brings what the screen's board now brings itself: two of one ESPHome id would stop the build.
            if not entry or self.blocked_record(record) or self.fits(entry, screen, deep=False) == 'built_in':
                continue
            variables = self.variables(entry, record)
            # A part that needs a feature is built only on a screen that has it (a voice answering out loud: a speaker).
            parts = [p['file'] for p in entry.manifest['parts']
                     if p['id'] in (record.get('parts') or []) and set(p['features']) <= have]
            name = f'plugin_{entry.id}'
            if record.get('source') == 'folder':
                # Relative to the ESPHome folder, so the app, Device Builder and a shared folder find the same files.
                base = f'../{FOLDER}/{entry.id}'
                include = f'!include {base}/plugin.yaml' if not variables else \
                    '!include {file: %s/plugin.yaml, vars: %s}' % (base, json.dumps(variables))
                packages.append(f'  {name}: {include}')
                for part in parts:
                    packages.append(f'  {name}_{Path(part).stem}: !include {base}/{part}')
                components.append(f'  - source: {{type: local, path: {base}/components}}')
                continue
            folder = '' if entry.path in ('', '.') else entry.path.rstrip('/') + '/'
            # Every source but a folder is pinned to one commit: what is built is what the editor showed.
            packages += [f'  {name}:', f'    url: {entry.repo}', f'    ref: {entry.ref}  # {entry.id} {entry.version}',
                         '    refresh: never', '    files:', f'      - path: {folder}plugin.yaml']
            if variables:
                packages.append(f'        vars: {json.dumps(variables)}')
            packages += [f'      - path: {folder}{part}' for part in parts]
            components += ['  - source:', '      type: git', f'      url: {entry.repo}', f'      ref: {entry.ref}',
                           f'      path: {folder}components', '    refresh: never']
        lines = ['# Written by Tessera. Change plugins and icons in Tessera, not here.']
        fonts = self.manager.icons.font_lines(inbox) if inbox and getattr(self.manager, 'icons', None) else []
        if packages:
            lines += ['packages:', *packages, 'external_components:', *components]
        large = self.manager.icons.large_lines(inbox) if inbox and getattr(self.manager, 'icons', None) else []
        lines += large + fonts
        if not packages and not fonts and not large:
            lines.append('{}')
        return '\n'.join(lines) + '\n'

    def attach_line(self, profile_name):
        return f'packages:\n  tessera_plugins: !include {Path(profile_name).stem}.plugins.yaml'

    def file_for(self, inbox):
        screen = self.manager.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        profile, _ = self.manager.updates.resolve(screen)
        name = profile or f'{screen.get("node") or "screen"}.yaml'
        return {'file': f'{Path(name).stem}.plugins.yaml', 'content': self.sidecar(screen['id']),
                'line': self.attach_line(name), 'own_yaml': not profile}

    def forget_screen(self, inbox):
        for record in self.store.of(inbox):
            self.store.remove(inbox, record['id'])
            self.secrets.drop_scope(record['id'], inbox)
            if not self.store.in_use(record['id']):
                self.secrets.drop_plugin(record['id'])

    def set_secret(self, plugin, input_id, value):
        """A secret for every screen, for the plugin of this id the editor lists (its origin keeps it from a fork)."""
        entry = self.listed().get(plugin) or self.known(plugin)
        spec = entry and next((i for i in entry.manifest['inputs'] if i['id'] == input_id and i['kind'] == 'secret'), None)
        if not spec or (value is not None and (not isinstance(value, str) or len(value) > 256)):
            raise ValueError(t('addon.errors.plugins.request'))
        self.secrets.set(plugin, input_id, (value or '').strip(), origin=None if entry.source == 'folder' else entry.origin)
        self.manager.ha.changed.set()
        return {'set': bool(value)}
