"""What a tool of the MCP server is: its name, its words, its arguments, and how these are checked (docs/MCP.md).

The schemas stay plain on purpose: Home Assistant turns each into its own (mcp/coordinator.py, probatio.from_openapi), and one
schema it cannot read takes every tool of the server away. So there is no $ref, no oneOf and no anyOf here
(tests/test_mcp_tools.py)."""
from dataclasses import dataclass, field
import difflib
import json
import time

ANY = {}
# A list and a text no tool needs longer: every tile of a page, and a long template.
MOST_ITEMS, MOST_TEXT = 200, 8000


class Refused(ValueError):
    """What was asked cannot be done; the words say why and what to do instead."""


@dataclass
class Answer:
    """What a tool says: one plain sentence, and the data. Names and texts from the home stay in the data, so a sentence
    of the server never carries words somebody else wrote."""
    said: str
    data: dict = field(default_factory=dict)


@dataclass(frozen=True)
class Tool:
    name: str
    title: str
    words: str
    run: object
    args: dict = field(default_factory=dict)
    needs: tuple = ()
    reads: bool = False      # changes nothing
    destroys: bool = False   # may take away something a person made
    again: bool = False      # twice the same is as once

    def listed(self):
        """The tool as tools/list tells of it."""
        return {'name': self.name, 'title': self.title, 'description': self.words,
                'inputSchema': {'type': 'object', 'properties': self.args, **({'required': list(self.needs)} if self.needs else {})},
                'annotations': {'title': self.title, 'readOnlyHint': self.reads, 'destructiveHint': self.destroys,
                                'idempotentHint': self.reads or self.again, 'openWorldHint': False}}

    def checked(self, given):
        """The arguments as the tool takes them, or Refused with what to change."""
        if given is None:
            given = {}
        if not isinstance(given, dict):
            raise Refused('The arguments must be an object.')
        return checked_object(given, self.args, self.needs, self.name)


# ----- The schemas

def text(words, values=None):
    return {'type': 'string', 'description': words, **({'enum': list(values)} if values else {})}


def number(words, low=None, high=None):
    return {'type': 'integer', 'description': words, **({'minimum': low} if low is not None else {}),
            **({'maximum': high} if high is not None else {})}


def flag(words):
    return {'type': 'boolean', 'description': words}


def several(words, item):
    return {'type': 'array', 'description': words, 'items': item}


def thing(words='', needs=(), **fields):
    """An object. One with `fields` takes others as well (a tile has far more options than its schema names): what the
    reader does not know, it refuses by name."""
    return {'type': 'object', **({'description': words} if words else {}), **({'properties': fields} if fields else {}),
            **({'required': list(needs)} if needs else {}), 'additionalProperties': True}


def brief(fields):
    """The same arguments without their words, for a tool that points to the one that has them: an assistant carries every
    schema along in every conversation, a small one at home as well."""
    def bare(schema):
        out = {key: value for key, value in schema.items() if key != 'description'}
        if 'items' in out:
            out['items'] = bare(out['items'])
        if 'properties' in out:
            out['properties'] = brief(out['properties'])
        return out
    return {name: bare(schema) for name, schema in fields.items()}


# The argument nearly every tool has.
SCREEN = text('The screen: its name, its room or its title. May be left out with one screen.')


# ----- The check

def line(text, most=80):
    """Text somebody gave as one short line, for a refusal, the list of changes or the log."""
    text = ' '.join(''.join(char if char.isprintable() else ' ' for char in str(text)[:most * 4]).split())
    return text if len(text) <= most else text[:most - 3] + '...'


class Pace:
    """What makes a screen blink or sound goes a few times a minute, not more."""

    def __init__(self, most=6, within=60, clock=time.monotonic):
        self.most, self.within, self.clock, self.sent = most, within, clock, []

    def take(self, what):
        now = self.clock()
        self.sent = [at for at in self.sent if now - at < self.within]
        if len(self.sent) >= self.most:
            raise Refused(f'{self.most} {what} went out in the last minute. Wait a moment before the next one.')
        self.sent.append(now)


def near(word, known):
    """The known words closest to one that is not known, for "did you mean"."""
    return difflib.get_close_matches(str(word), [str(item) for item in known], n=3, cutoff=0.6)


def unknown(what, word, known, where=''):
    """The refusal of a name that is not there, with the nearest that are."""
    word = line(word)
    close = near(word, known)
    listing = sorted(str(item) for item in known)
    hint = f' Did you mean {" or ".join(close)}?' if close else ''
    shown = f' Known: {", ".join(listing[:60])}{", ..." if len(listing) > 60 else ""}.' if listing and not (close and len(listing) > 40) else ''
    return Refused(f'There is no {what} "{word}"{where}.{hint}{shown}')


def checked_object(given, args, needs, where):
    out = {}
    for name, value in given.items():
        if name not in args:
            raise unknown('argument', name, args, f' in {where}')
        if value is not None:
            out[name] = checked_value(value, args[name], name)
    missing = [name for name in needs if name not in out]
    if missing:
        raise Refused(f'{where} needs {" and ".join(missing)}.')
    return out


def _parsed(value, kind):
    """A list or an object that came as JSON text, which some assistants send."""
    if isinstance(value, str) and value.strip()[:1] in ('[', '{'):
        try:
            found = json.loads(value)
        except ValueError:
            return value
        return found if isinstance(found, kind) else value
    return value


def _string(value, schema, where):
    if isinstance(value, bool) or not isinstance(value, (str, int, float)):
        raise Refused(f'{where} must be text.')
    value = str(value)
    if len(value) > MOST_TEXT:
        raise Refused(f'{where} is too long: {MOST_TEXT} characters at most.')
    values = schema.get('enum')
    if values and value not in values:
        found = next((item for item in values if item.casefold() == value.strip().casefold()), None)
        if found is None:
            raise Refused(f'{where} must be one of {", ".join(values)}.')
        return found
    return value


def _integer(value, schema, where):
    if isinstance(value, str) and value.strip().lstrip('-').isdigit():
        value = int(value)
    if isinstance(value, float) and value.is_integer():
        value = int(value)
    if type(value) is not int:
        raise Refused(f'{where} must be a whole number.')
    low, high = schema.get('minimum'), schema.get('maximum')
    if (low is not None and value < low) or (high is not None and value > high):
        raise Refused(f'{where} must be {f"from {low} to {high}" if None not in (low, high) else f"at least {low}" if high is None else f"at most {high}"}.')
    return value


def _boolean(value, schema, where):
    if isinstance(value, str) and value.strip().lower() in ('true', 'false'):
        value = value.strip().lower() == 'true'
    if not isinstance(value, bool):
        raise Refused(f'{where} must be true or false.')
    return value


def _array(value, schema, where):
    value = _parsed(value, list)
    if not isinstance(value, list):
        value = [value]   # one where several may be
    if len(value) > MOST_ITEMS:
        raise Refused(f'{where} holds {len(value)} items; {MOST_ITEMS} at most.')
    return [checked_value(item, schema.get('items') or ANY, f'{where}[{at + 1}]') for at, item in enumerate(value)]


def _object(value, schema, where):
    value = _parsed(value, dict)
    needs = schema.get('required') or ()
    if isinstance(value, str) and len(needs) == 1:
        value = {needs[0]: value}   # "light.kitchen" for a tile that is nothing but its entity
    if not isinstance(value, dict):
        raise Refused(f'{where} must be an object.')
    fields = schema.get('properties') or {}
    out = {name: checked_value(item, fields[name], f'{where}.{name}') if name in fields and item is not None else item
           for name, item in value.items()}
    missing = [name for name in schema.get('required') or () if out.get(name) is None]
    if missing:
        raise Refused(f'{where} needs {" and ".join(missing)}.')
    return out


CHECKS = {'string': _string, 'integer': _integer, 'boolean': _boolean, 'array': _array, 'object': _object}


def checked_value(value, schema, where):
    check = CHECKS.get(schema.get('type'))
    return check(value, schema, where) if check else value
