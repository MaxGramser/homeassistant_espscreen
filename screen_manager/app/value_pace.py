"""How often a sensor's new value goes to the screens (GitHub #539).

Every message to a screen is an action in Home Assistant (`esphome.<node>_screen_message`), and Home Assistant's
recorder keeps every action it carries, with the message, for as long as it keeps its history (ten days unless set
otherwise). A power or current sensor reports every second or faster, so a few of them on a screen filled the database
with hundreds of thousands of actions a day. A person can only stop that by leaving every action out of the recorder.

So a sensor's value is paced: a sensor that sent nothing for SECONDS goes at once, so a jump (an oven that turns on)
shows straight away; one that sent within SECONDS waits, and whatever waits goes out together, in one round, as soon as
the first of them may go again. Sensors that keep changing fall into one beat of SECONDS that way, so a card drawn from
several of them (the energy card) is drawn once a beat, not once for each sensor. Only sensors are paced: a value of
anything a finger controls (a lamp, a switch, a blind) goes at once, as Home Assistant reports it.

What it knows: entity ids and the moment. What it does not: screens, tiles or messages. Manager.take_dirty asks it each
pass; tests/test_value_pace.py proves it.
"""

SECONDS = 5.0
PACED = ('sensor.',)


class ValuePace:
    def __init__(self, seconds=SECONDS):
        self.seconds = seconds
        # When each sensor may go again, and the sensors that changed while they had to wait.
        self.next, self.held = {}, set()

    def take(self, dirty, now):
        """The entities of `dirty` that go out in this pass, and the moment the waiting ones may go (None: none wait).
        `dirty` None means everything is drawn again: what waited goes with it."""
        if dirty is None:
            self.held = set()
            return None, None
        out = set()
        for entity in dirty:
            if not entity.startswith(PACED) or now >= self.next.get(entity, 0):
                out.add(entity)
            else:
                self.held.add(entity)
        # The waiting ones go together once the first of them may go: a beat, not one round for each sensor.
        if self.held and now >= min(self.next.get(entity, 0) for entity in self.held):
            out |= self.held
            self.held = set()
        self.next = {entity: moment for entity, moment in self.next.items() if moment > now}
        for entity in out:
            if entity.startswith(PACED):
                self.next[entity] = now + self.seconds
        due = min((self.next.get(entity, now) for entity in self.held), default=None)
        return out, due
