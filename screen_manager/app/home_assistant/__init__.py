"""Home Assistant as this app sees it: one websocket for what it has and what changes, its REST API for the rest. Every
subject is a trait of its own beside this file, with what it keeps in its `boot_<subject>`."""
from home_assistant.actions import Actions
from home_assistant.answers import Refused
from home_assistant.events import Events
from home_assistant.link import Link
from home_assistant.pictures import Pictures
from home_assistant.recorder import Recorder
from home_assistant.registries import Registries
from home_assistant.words import Words

__all__ = ('HomeAssistant', 'Refused')


class HomeAssistant(Link, Events, Words, Registries, Actions, Pictures, Recorder):
    def __init__(self, session, base, token):
        self.session, self.base, self.token = session, base.rstrip('/'), token
        self.boot_link()
        self.boot_events()
        self.boot_words()
        self.boot_registries()
        self.boot_actions()
