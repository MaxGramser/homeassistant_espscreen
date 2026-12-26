"""What a change of one screen's plugins comes to, before anything is built: what comes along with what was asked for, a
feature the person chooses a plugin for, what could go as well, and why it cannot be done. Changes.plan says it to the
editor, Changes.apply carries it out. tests/test_plugins.py."""
import core
import plugin_manifest as pm
from i18n import t


class Impossible(Exception):
    """The change cannot be done: `answer` is what the plan says instead."""

    def __init__(self, error, **more):
        super().__init__(error)
        self.answer = {'error': error, **more}


def feature_name(feature):
    return t(f'editor.plugins.features.{feature}') if feature in pm.FEATURES else feature


class Plan:
    """The plugins asked for come with what they need: a plugin of `requires.plugins` the screen lacks, from the index,
    and for a feature of `requires.features` the screen lacks, the one plugin that brings it and fits; when several
    do, the person chooses (`providers`: {feature: id}), and when none does it cannot be done. One screen has one of
    each feature. A plugin another one on the screen needs is only removed together with it."""

    def __init__(self, plugins, screen, body, language='en'):
        self.plugins, self.screen, self.language = plugins, screen, language
        adds, removes = body.get('add') or [], body.get('remove') or []
        if not isinstance(adds, list) or not isinstance(removes, list) or len(adds) > 8 or len(removes) > 8:
            raise ValueError(t('addon.errors.plugins.request'))
        self.adds, self.removes = adds, {plugin for plugin in removes if isinstance(plugin, str)}
        self.chosen = body.get('providers') if isinstance(body.get('providers'), dict) else {}
        records = [record for record in plugins.store.of(screen['id']) if record['id'] not in self.removes]
        # What the screen runs once this is done: grows with what comes along.
        self.on = {record['id']: entry for record in records if (entry := plugins.entry_for(record))}
        self.came_along = {record['id'] for record in records if record.get('auto')}
        self.board = set(core.SHAPES.get(core.board_of(screen), {}).get('features') or [])
        self.steps, self.queue, self.choose = {}, [], []

    def made(self):
        """{"add": [{"entry", "auto", "for"}], "remove": [ids], "choose": [{"feature", "for", "options"}], "orphans":
        [ids], "error": text}."""
        try:
            self.take_asked()
            self.take_needed()
            self.check_features()
            self.check_removed()
        except Impossible as reason:
            return reason.answer
        return {'add': list(self.steps.values()), 'remove': sorted(self.removes), 'choose': self.choose,
                'orphans': self.orphans(), 'error': None}

    def name(self, entry):
        return entry.text('name', self.language)

    def take(self, entry, auto, needed_by):
        self.steps[entry.id] = {'entry': entry, 'auto': auto, 'for': needed_by}
        self.on[entry.id] = entry
        self.queue.append(entry)

    def take_asked(self):
        for item in self.adds:
            entry = self.plugins.entry_asked(item)
            reason = self.plugins.fits(entry, self.screen, deep=False)
            if reason:
                raise Impossible(self.misfit(reason, entry))
            # `auto`: the editor sends what its plan showed as coming along with the rest, with what was filled in.
            self.take(entry, item.get('auto') is True, [])

    def misfit(self, reason, entry):
        """Why a plugin asked for cannot go on this screen, in a sentence."""
        more = {'version': entry.manifest['requires'].get('esphome', '')} if reason == 'esphome' else {}
        return t(f'addon.errors.plugins.misfit_{reason}', name=self.name(entry), **more)

    def take_needed(self):
        seen = set()
        while self.queue:
            entry = self.queue.pop(0)
            if entry.id in seen:
                continue
            seen.add(entry.id)
            for need in entry.manifest['requires']['plugins']:
                if need not in self.on:
                    self.come_along(self.plugin_needed(need, entry), entry)
            for feature in entry.manifest['requires']['features']:
                if feature not in self.board and not self.bringing(feature):
                    self.bring(feature, entry)

    def come_along(self, entry, why):
        if entry.id in self.steps:
            self.steps[entry.id]['for'].append(why.id)
        else:
            self.take(entry, True, [why.id])

    def plugin_needed(self, need, entry):
        other = self.plugins.index.get(need)
        if other is None:
            raise Impossible(t('addon.errors.plugins.requires_unknown', name=self.name(entry), other=need))
        if self.plugins.fits(other, self.screen, deep=False):
            raise Impossible(t('addon.errors.plugins.requires_misfit', name=self.name(entry), other=self.name(other)))
        return other

    def bringing(self, feature):
        return [entry for entry in self.on.values() if feature in entry.manifest['provides']]

    def bring(self, feature, entry):
        """A plugin that brings a feature `entry` needs: the one the person chose, or the only one."""
        options = [option for option in self.plugins.providers(feature, self.screen) if option.id not in self.removes]
        chosen = next((option for option in options if option.id == self.chosen.get(feature)), None)
        if chosen is None and len(options) == 1:
            chosen = options[0]
        if chosen is not None:
            self.come_along(chosen, entry)
        elif options:
            self.choose.append({'feature': feature, 'for': entry.id, 'options': [option.id for option in options]})
        else:
            raise Impossible(t('addon.errors.plugins.feature_missing', name=self.name(entry), feature=feature_name(feature)))

    def check_features(self):
        """One of each feature: two plugins, or a board and a plugin, cannot both bring a speaker (one ESPHome id)."""
        for feature in pm.FEATURES:
            bringing = self.bringing(feature)
            if len(bringing) + (feature in self.board) > 1:
                raise Impossible(t('addon.errors.plugins.feature_conflict', feature=feature_name(feature),
                                   names=', '.join(self.name(entry) for entry in bringing)))

    def check_removed(self):
        """What is removed must not leave another plugin without what it needs."""
        have = self.board | {feature for entry in self.on.values() for feature in entry.manifest['provides']}
        for plugin in self.removes:
            record = self.plugins.store.get(self.screen['id'], plugin)
            gone = self.plugins.entry_for(record) if record else None
            if gone is None:
                continue
            lost = {feature for feature in gone.manifest['provides'] if feature not in have}
            needing = [entry for entry in self.on.values() if plugin in entry.manifest['requires']['plugins']
                       or lost & set(entry.manifest['requires']['features'])]
            if needing:
                raise Impossible(t('addon.errors.plugins.needed_by', name=self.name(gone),
                                   others=', '.join(self.name(entry) for entry in needing)),
                                 needed_by={plugin: [entry.id for entry in needing]})

    def orphans(self):
        """Plugins that only came along for something that is now gone: the editor offers to remove them as well."""
        wants = [entry.manifest['requires'] for entry in self.on.values()]
        plugins = {plugin for want in wants for plugin in want['plugins']}
        features = {feature for want in wants for feature in want['features']} - self.board
        return sorted(plugin for plugin, entry in self.on.items()
                      if plugin in self.came_along and plugin not in self.steps and plugin not in plugins
                      and not features & set(entry.manifest['provides']))
