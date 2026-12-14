"""How often a tile drawn from sensors goes to its screen (GitHub #539).

Every message to a screen is an action in Home Assistant (`esphome.<node>_screen_message`), and Home Assistant's
recorder keeps every action it carries, with the message, for as long as it keeps its history (ten days unless set
otherwise). A power or current sensor reports every second or faster, so a few of them on a screen filled the database
with hundreds of thousands of actions a day. A person can only stop that by leaving every action out of the recorder.

So a tile, or a page's top bar, that is drawn anew only because sensors changed is paced, one beat of SECONDS for each:
one that sent nothing for SECONDS goes at once, so a jump (an oven that turns on) shows straight away; one that sent
within SECONDS keeps what it sent, and is drawn with the sensors' last values when its beat comes. A card drawn from
several sensors (the energy card) is one tile with one beat, however many of its sensors take turns. Whatever else
changed goes at once: a lamp, a switch, a blind, anything a finger controls, as Home Assistant reports it.

What it knows: a key for each tile or bar (the add-on's: screen and index), the entity ids that changed, and the moment.
What it does not: screens, messages or Home Assistant. Manager.paced asks it for each tile, Manager.take_dirty for the
beats that came; tests/test_value_pace.py proves it.
"""

SECONDS = 5.0
PACED = ('sensor.',)


class ValuePace:
    def __init__(self, seconds=SECONDS):
        self.seconds = seconds
        # When each tile may go again, and the entities that changed for the tiles that wait.
        self.next, self.held = {}, {}

    def go(self, key, changed, now):
        """Whether the tile `key`, drawn anew because `changed` changed, goes out now. False: only sensors changed and it
        went out within SECONDS, so it keeps what it sent until its beat (beat())."""
        if changed and all(entity.startswith(PACED) for entity in changed) and now < self.next.get(key, 0):
            self.held.setdefault(key, set()).update(changed)
            return False
        self.next[key] = now + self.seconds
        self.held.pop(key, None)
        return True

    def beat(self, now):
        """The entities of the tiles whose beat came, which count as changed once more so those tiles are drawn with their
        sensors' last values, and the moment the next beat comes (None: no tile waits)."""
        entities = set()
        for key in [key for key in self.held if now >= self.next.get(key, 0)]:
            entities |= self.held.pop(key)
        self.next = {key: moment for key, moment in self.next.items() if moment > now}
        return entities, min((self.next[key] for key in self.held), default=None)
