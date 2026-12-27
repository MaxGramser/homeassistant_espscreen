"""One plugin on its way onto a screen: what a person filled in, checked, and the record the app keeps of it once the
plugins file is written (Changes.apply). tests/test_plugins.py."""
import time

import plugin_manifest as pm
from i18n import t
from plugins.known import record_origin


class Addition:
    """`step`: the plan's ({"entry", "auto"}, plugins/plan.py). `item`: what the editor sent for it. `had`: the record of
    this plugin on the screen now, or None. `builds`: whether this app builds the screen. ValueError where it may not go."""

    def __init__(self, step, item, had, builds):
        self.entry, self.item, self.had = step['entry'], item, had
        self.came_along = step['auto']
        # Another plugin of this id on this screen (a fork, a folder being made) is replaced only when the person
        # said so: an update never moves a screen to another repository by itself.
        if had and record_origin(had) != self.entry.origin and item.get('switch') is not True:
            raise ValueError(t('addon.errors.plugins.other_origin', name=self.entry.text('name'), origin=record_origin(had)))
        # What this screen has now: an update that leaves an input or its parts out keeps what was filled in when
        # the plugin was added (a calendar, a part that is on), so nothing is lost by updating.
        self.same = had if had and record_origin(had) == self.entry.origin else {}
        self.values, self.secrets = self.filled_in()
        self.parts = self.parts_on()
        self.check_consent()
        self.record = self.made(builds)

    @property
    def secret_origin(self):
        return None if self.entry.source == 'folder' else self.entry.origin

    def filled_in(self):
        """({input: value}, [(input, secret, for every screen)])."""
        values, secrets = self.item.get('values') or {}, self.item.get('secrets') or {}
        if not isinstance(values, dict) or not isinstance(secrets, dict):
            raise ValueError(t('addon.errors.plugins.request'))
        kept, hidden = {}, []
        for spec in self.entry.manifest['inputs']:
            secret, name = spec['kind'] == 'secret', spec['id']
            given = (secrets if secret else values).get(name)
            if given is not None and (not isinstance(given, str) or len(given) > 256):
                raise ValueError(t('addon.errors.plugins.request'))
            before = (self.same.get('values') or {}).get(name)
            if given:
                if secret:
                    hidden.append((name, given, spec['scope'] == 'all'))
                else:
                    kept[name] = given.strip()
            elif given is None and before and not secret:
                kept[name] = before
        return kept, hidden

    def parts_on(self):
        parts = self.entry.manifest['parts']
        asked = self.item.get('parts')
        if not isinstance(asked, list):
            asked = self.same.get('parts', [part['id'] for part in parts if part['default']])
        known = {part['id'] for part in parts}
        return [part for part in asked if part in known]

    def check_consent(self):
        """An update that asks for more than the person agreed to waits for their yes (the editor asks again)."""
        agreed = self.same.get('consent', {}).get('permissions')
        if agreed and agreed != pm.permission_hash(self.entry.manifest) and self.item.get('consent') is not True:
            raise ValueError(t('addon.errors.plugins.consent', name=self.entry.text('name')))

    def made(self, builds):
        entry, had = self.entry, self.had
        record = {'id': entry.id, 'source': entry.source, 'repo': entry.repo, 'path': entry.path, 'ref': entry.ref,
                  'version': entry.version, 'parts': self.parts, 'values': self.values}
        if entry.repo_id:
            record['repo_id'] = entry.repo_id
        if entry.branch:
            record['branch'] = entry.branch
        # Came along: added for another plugin, and not asked for by name before or now.
        if self.came_along and (had is None or had.get('auto')):
            record['auto'] = True
        # Suggested for the board's own hardware (plugin_defaults.py) and said yes to.
        if self.item.get('suggested') is True and (not had or had.get('suggested')):
            record['suggested'] = True
        if builds and self.ran_before:
            record['previous'] = {key: value for key, value in self.ran_before.items() if key not in ('previous', 'failed_update')}
        return {**record, 'consent': {'permissions': pm.permission_hash(entry.manifest), 'at': int(time.time())},
                'state': 'building' if builds else 'active'}

    @property
    def ran_before(self):
        """What the screen ran before, built and working: a build that fails puts it back (_settle_build), so a failed
        update never leaves a screen whose plugins file no longer builds."""
        if not self.had:
            return None
        return self.had.get('previous') or (self.had if self.had.get('state', 'active') == 'active' else None)
