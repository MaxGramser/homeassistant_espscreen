"""How far each profile's firmware came towards its screen, kept over a restart of the app.

New screen writes a profile before anything is built, so one whose installation broke off stays behind. Whether that one
can be thrown away depends on this: a screen that runs its firmware holds the profile's keys, and without them Home
Assistant cannot take the screen in until it is installed again over USB. The steps, each further than the one before:

- `made`: this app wrote the profile and its firmware never left the app;
- `tried`: writing it over Home Assistant's own USB port began, and nobody saw it end;
- `downloaded`: its image was fetched, by the page that writes it or by a person;
- `installed`: it was seen going on.

A profile without a word here (made before the app kept this, or by hand) may be on a screen: nobody knows.
tests/test_unfinished.py."""
import logging

import atomic

LOG = logging.getLogger('screen_manager')
STEPS = ('made', 'tried', 'downloaded', 'installed')


class Reached:
    def __init__(self, path, there):
        """`path`: the file it is kept in. `there(file)`: whether that profile still exists, asked as the file is written,
        so one deleted outside this app is forgotten."""
        self.path, self.there = path, there
        data = atomic.read_json(path, 1)
        kept = data.get('profiles') if data else None
        self.steps = {str(file): step for file, step in kept.items() if step in STEPS} if isinstance(kept, dict) else {}

    def of(self, file):
        return self.steps.get(file)

    def at(self, step):
        return {file for file, its in self.steps.items() if its == step}

    def made(self, file):
        """A new profile, also when one of that name was here before."""
        self._put(file, 'made')

    def came(self, file, step):
        """Its firmware came this far; never back to an earlier step."""
        if file not in self.steps or STEPS.index(step) > STEPS.index(self.steps[file]):
            self._put(file, step)

    def forget(self, file):
        if self.steps.pop(file, None) is not None:
            self._save()

    def _put(self, file, step):
        if self.steps.get(file) != step:
            self.steps[file] = step
            self._save()

    def _save(self):
        self.steps = {file: step for file, step in self.steps.items() if self.there(file)}
        try:
            atomic.write_json(self.path, {'version': 1, 'profiles': self.steps})
        except OSError as error:
            LOG.warning('Could not keep how far the firmware of new screens came (%s)', type(error).__name__)
