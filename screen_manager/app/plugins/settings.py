"""The settings a plugin adds to a screen (entity_settings.py)."""
import entity_settings
from i18n import t


class Settings:
    # The rows and their Home Assistant calls are a board's extras' too: entity_settings.py is the one way both go.
    SETTING_DOMAINS = entity_settings.SETTING_DOMAINS

    STATUS_DOMAINS = entity_settings.STATUS_DOMAINS

    object_id = staticmethod(entity_settings.object_id)

    def _setting_entities(self, screen, entry):
        """{key: entity_id} of a plugin's settings and their status sensors on this screen (entity_settings.entities)."""
        return entity_settings.entities(self.manager, screen, entry.manifest['settings'])

    def setting_row(self, setting, entities, states, entry, online):
        """One row as the editor draws it, with the plugin's own words (entity_settings.row)."""
        return entity_settings.row(setting, entities, states, entry.texts.get(setting['label']) or {'en': setting['label']},
                                   entry.texts.get(setting['hint']) if setting['hint'] else None, online)

    def settings_for(self, inbox, language='en'):
        """The plugins' settings of one screen, as the editor draws them: [{plugin, name, rows: [{key, entity, kind,
        label, hint, value, available, ...}]}]; a button's row has its `status`, a text's `max` and `password`."""
        screen = self.manager.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        states = getattr(self.manager.ha, 'states', {}) or {}
        out = []
        for record in self.store.of(screen['id']):
            entry = self.entry_for(record)
            if not entry or not entry.manifest['settings']:
                continue
            entities = self._setting_entities(screen, entry)
            rows = [self.setting_row(setting, entities, states, entry, screen.get('online'))
                    for setting in entry.manifest['settings']]
            out.append({'plugin': entry.id, 'name': entry.texts.get('name') or {'en': entry.id}, 'rows': rows})
        return out

    async def set_setting(self, inbox, entity, value):
        """Change one plugin setting of this screen through Home Assistant: only an entity a plugin on the screen names
        in its manifest's `settings`, of that screen's own device. A button is pressed (value true)."""
        screen = self.manager.screen(inbox)
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        allowed = set()
        for record in self.store.of(screen['id']):
            entry = self.entry_for(record)
            if entry:
                keys = {setting['key'] for setting in entry.manifest['settings']}
                allowed |= {eid for key, eid in self._setting_entities(screen, entry).items() if key in keys}
        if entity not in allowed:
            raise ValueError(t('addon.errors.plugins.request'))
        return await entity_settings.change(self.manager, entity, value, t('addon.errors.plugins.request'))
