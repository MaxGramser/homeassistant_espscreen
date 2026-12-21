"""What the editor's Preview asks while someone walks through it (web/src/components/PreviewDialog.vue, docs/PAGES.md "Preview").

The real firmware in the browser does what a screen does on a tap: it calls an action of Home Assistant, or asks this app
for what a card shows (its history, the details of an event, the folders of a player). It is answered by the very code
that answers a screen (the `answer_*` of server.Manager): the preview is an inbox of its own, as it is for its pictures
(preview_images.inbox_of), and while one of its questions is being answered that inbox has a screen, a layout and a place
where the answers go (`asking`). So a card's window shows here what it shows on the glass, and nothing of it is written twice.

What only reads is always answered. What does something at home (an action, play, tick an item, a button) goes only with
`control`, which the person switches on in the Preview; without it the firmware hears that it did not happen.
"""
import asyncio
import contextvars
import re

import button as button_tile
import calendar_feed
import core
import energy_history
import light_effects
import media_library
import preview_images
import speakers
import todo_feed

HISTORY = 'esphome.screen_history'
# Each event of a card, and which of the manager's answers it gets.
READS = {HISTORY: 'answer_history', light_effects.OPTIONS_EVENT: 'answer_options', calendar_feed.EVENT: 'answer_calendar',
         energy_history.EVENT: 'answer_energy', media_library.BROWSE_EVENT: 'answer_browse'}
DOES = {media_library.PLAY_EVENT: 'answer_play', speakers.SPEAKER_EVENT: 'answer_speaker', todo_feed.EVENT: 'answer_todo',
        button_tile.EVENT: 'answer_button'}
# An action of Home Assistant that does not answer holds the finger no longer than this.
ACTION_SECONDS = 5


class Asking:
    """One preview while a question of it is answered: the screen it stands for, its layout, and what it is told."""

    def __init__(self, manager, shape, revision):
        self.inbox = preview_images.inbox_of(revision)
        self.screen = preview_images.screen_of(shape, self.inbox)
        self.features = core.PreviewFeatures(shape.get('board') if isinstance(shape.get('board'), str) else '')
        self.layout = {'tiles': manager.layout_tiles(self.inbox)}
        self.record = manager.preview_records.get(revision)
        self.said = []


_asking = contextvars.ContextVar('preview_asking', default=None)


def asking(inbox):
    """The preview of this inbox whose question is being answered now, or None: a real screen, or nobody asks."""
    now = _asking.get()
    return now if now is not None and now.inbox == inbox else None


def fields_of(command):
    """The data of a question as the firmware sends it: short names, text for values."""
    fields = command.get('data')
    if not isinstance(fields, dict) or len(fields) > 32 or any(
            not isinstance(key, str) or not re.fullmatch(r'[a-z0-9_]{1,64}', key) or
            not isinstance(value, str) or len(value) > 4096 for key, value in fields.items()):
        raise ValueError('Invalid preview request data.')
    return fields


async def act(manager, service, fields):
    """An action on one entity, by the actions Home Assistant offers for it: never anything else of Home Assistant."""
    target = fields.get('entity_id')
    if not core.entity_id(target) or target not in manager.ha.states:
        raise ValueError('The command must target an existing Home Assistant entity.')
    actions = await manager.ha.entity_actions(target)
    if actions is None:
        raise ConnectionError('Home Assistant actions are not available yet.')
    if service not in actions:
        raise ValueError('Home Assistant does not offer this action for that entity.')
    await asyncio.wait_for(manager.ha.call(service, fields), timeout=ACTION_SECONDS)


async def answer(manager, data):
    """{'done': whether it happened, 'messages': what the firmware is told}."""
    if not isinstance(data, dict) or not isinstance(data.get('request'), dict) or not isinstance(data.get('shape'), dict):
        raise ValueError('A request and a preview shape are required.')
    shape, command, control = data['shape'], data['request'], data.get('control') is True
    if any(type(shape.get(key)) is not int or not low <= shape[key] <= high
           for key, low, high in (('width', 160, 2560), ('height', 160, 2560), ('columns', 1, 8), ('rows', 1, 8))):
        raise ValueError('Invalid preview shape.')
    service = command.get('service')
    if not isinstance(service, str) or not re.fullmatch(r'[a-z0-9_]{1,64}\.[a-z0-9_]{1,64}', service) or command.get('templates'):
        raise ValueError('Invalid preview request.')
    fields = fields_of(command)
    if command.get('event') is not True:
        if control:
            await act(manager, service, fields)
        return {'done': control, 'messages': []}
    does = DOES.get(service)
    if does and not control:
        return {'done': False, 'messages': []}
    name = does or READS.get(service)
    if not name:
        return {'done': False, 'messages': []}
    preview = Asking(manager, shape, data.get('revision'))
    token = _asking.set(preview)
    try:
        await getattr(manager, name)({**fields, 'inbox': preview.inbox})
    finally:
        _asking.reset(token)
    return {'done': True, 'messages': preview.said}
