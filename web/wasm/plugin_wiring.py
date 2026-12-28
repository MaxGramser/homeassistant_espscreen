"""What a screen's build wires into a plugin, read for the preview (docs/EMULATOR_ARCHITECTURE.md, "What a plugin is wired to").

On a screen ESPHome reads the plugin's `plugin.yaml`, makes the entities in it (a sensor of Home Assistant, a switch, a
number) and runs the component's `to_code` (components/<name>/__init__.py), which hands them to the plugin:
`cg.add(var.set_message(await cg.get_variable(config["message"])))`. A module for the preview needs the same calls with
stand-ins for the entities (host_include/host_entities.h), so this reads both files and says:

    entities   each one the plugin is handed: its kind, what it starts with, and where its value comes from
    calls      the setters of `to_code` in their order, with their values
    defines    what `to_code` defines (cg.add_define)

`to_code` is READ, never run. A plugin is someone else's code, and the place that builds its module may hold keys that
code has no business with. The reader knows the part of Python such a function is written in (the config's keys, the
module's own constants, if, for, f-strings) and the few calls of ESPHome that hand something over. Anything else is
said with its line, as the reason this plugin keeps its placeholder: never guessed, since a setter that was not called
is a null pointer on the page of whoever opens the editor.

The app fills the stand-ins (screen_manager/app/plugin_reads.py) with what each `source` names:

    {"entity": "${CALENDAR}", "default": "calendar.waste", "attribute": "message"}   Home Assistant's own entity
    {"own": "waste_in_top_bar"}                                                      the screen's entity of that name
"""
import ast
from dataclasses import dataclass, field
import json
import re

import yaml


class Unread(Exception):
    """Something in the plugin's wiring the preview does not know, in one sentence."""


# The kinds of entity a plugin can be handed, by their key in plugin.yaml: the stand-in's class. The one table of them:
# a new kind is a class in host_entities.h and a line here.
KINDS = {'sensor': 'esphome::sensor::Sensor', 'text_sensor': 'esphome::text_sensor::TextSensor',
         'binary_sensor': 'esphome::binary_sensor::BinarySensor', 'switch': 'esphome::switch_::Switch',
         'number': 'esphome::number::Number', 'select': 'esphome::select::Select', 'button': 'esphome::button::Button'}
# Keys of plugin.yaml that make nothing a plugin draws with.
APART = ('defaults', 'substitutions')


@dataclass
class Entity:
    id: str
    kind: str
    source: dict | None            # where its value comes from; None for one nobody but the plugin sets
    start: object = None           # what it holds until then: a switch's bool, a number, a select's option
    options: list = field(default_factory=list)
    limits: tuple = ()             # a number's lowest, highest and step


@dataclass
class Wiring:
    entities: list = field(default_factory=list)
    calls: list = field(default_factory=list)      # (setter, [value or Ref])
    defines: list = field(default_factory=list)


@dataclass(frozen=True)
class Ref:
    """An entity of plugin.yaml, by its id."""
    id: str


class _Loader(yaml.SafeLoader):
    pass


# !lambda, !secret and the like are kept as a mark: only what needs their value stumbles over them.
@dataclass(frozen=True)
class Tagged:
    tag: str


_Loader.add_multi_constructor('!', lambda loader, suffix, node: Tagged(suffix))


def object_id(name):
    """An entity's name as ESPHome writes it in an id; the app's entity_settings.object_id."""
    return re.sub(r'[^a-zA-Z0-9_-]', '_', str(name).replace(' ', '_').lower())


# ---- plugin.yaml ----

def _entity(kind, item, defaults):
    platform, name = item.get('platform'), item.get('id')
    source, start, options, limits = None, None, [], ()
    if platform == 'homeassistant':
        wanted = str(item.get('entity_id') or '')
        source = {'entity': wanted, 'default': re.sub(r'\$\{?(\w+)\}?', lambda m: str(defaults.get(m[1], m[0])), wanted)}
        if item.get('attribute'):
            source['attribute'] = str(item['attribute'])
    elif platform == 'template':
        # A template entity is the screen's own: Home Assistant has it under the screen's device, by its name. A setting
        # holds what a person chose there. A sensor holds what its lambda worked out on the screen; one without a lambda
        # is the plugin's to fill (a timer that is done), and the screen's own timer says nothing of this preview's.
        if item.get('name') and not item.get('internal') and (kind in ('switch', 'number', 'select') or item.get('lambda')):
            source = {'own': object_id(item['name'])}
        if kind == 'switch':
            start = str(item.get('restore_mode', '')).upper() in ('RESTORE_DEFAULT_ON', 'ALWAYS_ON', 'RESTORE_INVERTED_DEFAULT_ON')
        elif kind == 'number':
            limits = tuple(float(item.get(key, fallback)) for key, fallback in (('min_value', 0), ('max_value', 100), ('step', 1)))
            start = float(item.get('initial_value', limits[0]))
        elif kind == 'select':
            options = [str(option) for option in item.get('options') or []]
            start = str(item.get('initial_option', options[0] if options else ''))
    else:
        return None
    return Entity(str(name), kind, source, start, options, limits)


def entities(config):
    """{id: Entity} of plugin.yaml, or the reason for one that is not known, kept until somebody asks for it: what the
    plugin is not handed is no part of what it draws."""
    defaults = {**(config.get('substitutions') or {}), **(config.get('defaults') or {})}
    found = {}
    for kind in KINDS:
        listed = config.get(kind) or []
        for item in listed if isinstance(listed, list) else [listed]:
            if not isinstance(item, dict) or not item.get('id'):
                continue
            try:
                found[str(item['id'])] = _entity(kind, item, defaults) or Unread(
                    f'plugin.yaml: {item["id"]} is a {kind} of the platform {item.get("platform")}, which the preview has no stand-in for')
            except (TypeError, ValueError):
                found[str(item['id'])] = Unread(f'plugin.yaml: {item["id"]} has a value the preview cannot read')
    return found


# ---- to_code ----

class _Plugin:
    """The plugin's own object in to_code."""


class _Setter:
    def __init__(self, name):
        self.name = name


class _Module:
    """Something imported: cg, cv, smart_display. Known by its path, worth only what `_call` knows of it."""
    def __init__(self, path):
        self.path = path


class _Skip(Exception):
    """`continue`."""


class _Stop(Exception):
    """`break` or `return`."""


BUILTINS = {'enumerate': lambda *a: list(enumerate(*a)), 'range': lambda *a: list(range(*a)), 'zip': lambda *a: list(zip(*a)),
            'len': len, 'str': str, 'int': int, 'float': float, 'bool': bool, 'list': list, 'tuple': tuple, 'sorted': sorted}
# What a text, a list or the config itself may be asked.
METHODS = {dict: ('get', 'items', 'keys', 'values'), str: ('format', 'lower', 'upper', 'replace', 'split', 'startswith', 'endswith'),
           list: ('index', 'count')}
COMPARE = {ast.In: lambda a, b: a in b, ast.NotIn: lambda a, b: a not in b, ast.Eq: lambda a, b: a == b, ast.NotEq: lambda a, b: a != b,
           ast.Is: lambda a, b: a is b, ast.IsNot: lambda a, b: a is not b, ast.Lt: lambda a, b: a < b, ast.LtE: lambda a, b: a <= b,
           ast.Gt: lambda a, b: a > b, ast.GtE: lambda a, b: a >= b}
ARITHMETIC = {ast.Add: lambda a, b: a + b, ast.Sub: lambda a, b: a - b, ast.Mult: lambda a, b: a * b}
MOST_STEPS = 20000


class _Reader:
    def __init__(self, tree, config, known):
        self.config, self.known = config, known
        self.wiring, self.used, self.steps = Wiring(), {}, 0
        self.names, self.later = {}, {}
        for node in tree.body:
            if isinstance(node, ast.Import):
                for name in node.names:
                    self.names[name.asname or name.name.split('.')[0]] = _Module(name.name)
            elif isinstance(node, ast.ImportFrom):
                for name in node.names:
                    # esphome.const names a key after itself: CONF_ID is "id", CONF_UPDATE_INTERVAL "update_interval".
                    self.names[name.asname or name.name] = name.name[5:].lower() if node.module == 'esphome.const' and name.name.startswith('CONF_') \
                        else _Module(f'{node.module}.{name.name}')
            elif isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
                self.later[node.targets[0].id] = node.value      # a constant, read when somebody asks for it

    def no(self, node, what):
        raise Unread(f'__init__.py line {getattr(node, "lineno", "?")}: {what}')

    def name(self, node):
        if node.id in self.names:
            return self.names[node.id]
        if node.id in self.later:
            value = self.value(self.later.pop(node.id))
            self.names[node.id] = value
            return value
        if node.id in BUILTINS:
            return BUILTINS[node.id]
        self.no(node, f'{node.id} is not something the preview knows')

    def value(self, node):
        self.steps += 1
        if self.steps > MOST_STEPS:
            self.no(node, 'to_code takes more steps than the wiring of a plugin has')
        if isinstance(node, ast.Constant):
            return node.value
        if isinstance(node, ast.Name):
            return self.name(node)
        if isinstance(node, ast.Await):
            return self.value(node.value)
        if isinstance(node, (ast.List, ast.Tuple)):
            parts = [(item, self.value(item.value if isinstance(item, ast.Starred) else item)) for item in node.elts]
            return [one for item, value in parts for one in (value if isinstance(item, ast.Starred) else [value])]
        if isinstance(node, ast.Dict) and None not in node.keys:
            return {self.value(key): self.value(item) for key, item in zip(node.keys, node.values)}
        if isinstance(node, ast.JoinedStr):
            return ''.join(str(part.value) if isinstance(part, ast.Constant) else str(self.value(part.value)) for part in node.values)
        if isinstance(node, ast.Subscript):
            holder, key = self.value(node.value), self.value(node.slice)
            try:
                return holder[key]
            except (KeyError, IndexError, TypeError):
                self.no(node, f'plugin.yaml gives no {key}')
        if isinstance(node, ast.Compare):
            left = self.value(node.left)
            for how, right in zip(node.ops, node.comparators):
                right = self.value(right)
                if type(how) not in COMPARE or not COMPARE[type(how)](left, right):
                    return False
                left = right
            return True
        if isinstance(node, ast.BoolOp):
            result = None
            for part in node.values:
                result = self.value(part)
                if bool(result) != isinstance(node.op, ast.And):
                    break
            return result
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.Not, ast.USub)):
            value = self.value(node.operand)
            return not value if isinstance(node.op, ast.Not) else -value
        if isinstance(node, ast.IfExp):
            return self.value(node.body if self.value(node.test) else node.orelse)
        if isinstance(node, ast.BinOp) and type(node.op) in ARITHMETIC:
            return ARITHMETIC[type(node.op)](self.value(node.left), self.value(node.right))
        if isinstance(node, ast.Attribute):
            return self.attribute(node, self.value(node.value), node.attr)
        if isinstance(node, ast.Call):
            return self.call(node)
        self.no(node, f'the preview does not read {type(node).__name__}')

    def attribute(self, node, holder, name):
        if isinstance(holder, _Plugin):
            return _Setter(name)
        if isinstance(holder, _Module):
            return _Module(f'{holder.path}.{name}')
        for kind, names in METHODS.items():
            if isinstance(holder, kind) and name in names:
                return getattr(holder, name)
        self.no(node, f'.{name} is not something the preview knows')

    def call(self, node):
        if isinstance(node.func, ast.Name) and node.func.id == 'getattr' and len(node.args) == 2:
            return self.attribute(node, self.value(node.args[0]), self.value(node.args[1]))
        what = self.value(node.func)
        if isinstance(what, _Setter):
            if node.keywords:
                self.no(node, f'{what.name} is called with names')
            return (what.name, [self.value(item) for item in node.args])
        if isinstance(what, _Module):
            return self.esphome(node, what.path)
        if callable(what) and not node.keywords:
            result = what(*[self.value(item) for item in node.args])
            return list(result) if not isinstance(result, (str, int, float, bool, list, dict, type(None))) else result
        self.no(node, 'a call the preview does not know')

    def esphome(self, node, path):
        """The calls of ESPHome's code generation a plugin's to_code is made of."""
        name = path.rsplit('.', 1)[-1]
        if path.startswith('esphome.codegen.'):
            if name in ('new_Pvariable', 'Pvariable'):
                if len(node.args) > 1:
                    self.no(node, 'the plugin is made with values in its constructor')
                return _Plugin()
            if name == 'register_component':
                return None
            if name == 'get_variable':
                return self.variable(node, self.value(node.args[0]))
            if name == 'add':
                given = self.value(node.args[0])
                if not (isinstance(given, tuple) and len(given) == 2):
                    self.no(node, 'cg.add is given something other than a call of the plugin')
                self.wiring.calls.append(given)
                return None
            if name == 'add_define':
                given = [self.value(item) for item in node.args]
                self.wiring.defines.append((str(given[0]), given[1] if len(given) > 1 else None))
                return None
        if path == 'esphome.components.smart_display.register_plugin':
            return None      # the module's start does it (build_plugin.glue)
        self.no(node, f'{path.removeprefix("esphome.")} has no stand-in in the preview')

    def variable(self, node, wanted):
        entity = self.known.get(wanted) if isinstance(wanted, str) else None
        if isinstance(entity, Unread):
            raise entity
        if entity is None:
            self.no(node, f'plugin.yaml has no entity {wanted!r} the preview knows')
        self.used.setdefault(wanted, entity)
        return Ref(wanted)

    def run(self, body):
        for node in body:
            if isinstance(node, ast.Expr):
                if not isinstance(node.value, ast.Constant):
                    self.value(node.value)
            elif isinstance(node, ast.Assign) and len(node.targets) == 1:
                self.bind(node.targets[0], self.value(node.value))
            elif isinstance(node, ast.If):
                self.run(node.body if self.value(node.test) else node.orelse)
            elif isinstance(node, ast.For):
                for item in self.value(node.iter):
                    self.bind(node.target, item)
                    try:
                        self.run(node.body)
                    except _Skip:
                        continue
            elif isinstance(node, ast.Continue):
                raise _Skip
            elif isinstance(node, ast.Return) and node.value is None:
                raise _Stop
            elif not isinstance(node, (ast.Pass, ast.Import, ast.ImportFrom)):
                self.no(node, f'the preview does not read {type(node).__name__}')

    def bind(self, target, value):
        if isinstance(target, ast.Name):
            self.names[target.id] = value
        elif isinstance(target, (ast.Tuple, ast.List)) and len(target.elts) == len(value):
            for part, item in zip(target.elts, value):
                self.bind(part, item)
        else:
            self.no(target, 'an assignment the preview does not read')


def read(package, component, source):
    """The wiring of the plugin whose component is `component`: `package` the text of its plugin.yaml, `source` that of
    components/<component>/__init__.py. Raises Unread with the one thing the preview does not know."""
    config = yaml.load(package, Loader=_Loader) or {}
    if not isinstance(config, dict):
        raise Unread('plugin.yaml is not a mapping')
    others = sorted(set(config) - set(KINDS) - set(APART) - {component})
    if others:
        raise Unread(f'plugin.yaml: {", ".join(others)} has no stand-in in the preview')
    own = config.get(component) or {}
    if not isinstance(own, dict):
        raise Unread(f'plugin.yaml: {component} is not a mapping')
    defaults = {**(config.get('substitutions') or {}), **(config.get('defaults') or {})}
    tree = ast.parse(source)
    to_code = next((node for node in tree.body if isinstance(node, (ast.AsyncFunctionDef, ast.FunctionDef)) and node.name == 'to_code'), None)
    if to_code is None:
        raise Unread('__init__.py has no to_code')
    reader = _Reader(tree, config, entities(config))
    # A value of the component's own that is one of its inputs (an entity id) stands by the input's default: the plugin
    # draws from it only through what the app sends it, and a module is the same for every screen.
    filled = lambda value: re.sub(r'\$\{?(\w+)\}?', lambda m: str(defaults.get(m[1], m[0])), value) if isinstance(value, str) \
        else [filled(item) for item in value] if isinstance(value, list) else value
    reader.names[to_code.args.args[0].arg] = {'id': component, **{str(key): filled(value) for key, value in own.items()}}
    try:
        reader.run(to_code.body)
    except _Stop:
        pass
    reader.wiring.entities = list(reader.used.values())
    return reader.wiring


# ---- The module's start, in C++ ----

def literal(value):
    if isinstance(value, bool):
        return 'true' if value else 'false'
    if isinstance(value, float):
        return f'{value!r}f'
    if isinstance(value, int):
        return str(value)
    if isinstance(value, str):
        return json.dumps(value, ensure_ascii=False)
    raise Unread(f'a setter is given {type(value).__name__}, which the preview cannot write down')


def cpp(wiring):
    """(the lines that make the stand-ins, the lines that hand them to `plugin`, the stand-in of each entity the app
    fills, in the order of `sources`: nullptr for one only the plugin sets)."""
    names = {entity.id: f'entity_{index}' for index, entity in enumerate(wiring.entities)}
    made = []
    for entity in wiring.entities:
        made.append(f'  auto *{names[entity.id]} = new {KINDS[entity.kind]}();')
        if entity.options:
            made.append(f'  {names[entity.id]}->host_options({{{", ".join(literal(option) for option in entity.options)}}});')
        if entity.limits:
            made.append(f'  {names[entity.id]}->host_limits({", ".join(literal(limit) for limit in entity.limits)});')
        if entity.start not in (None, ''):
            made.append(f'  {names[entity.id]}->host_start({literal(entity.start)});')
    handed = [f'  plugin->{setter}({", ".join(names[value.id] if isinstance(value, Ref) else literal(value) for value in values)});'
              for setter, values in wiring.calls]
    return made, handed, [names[entity.id] if entity.source else 'nullptr' for entity in wiring.entities]


def sources(wiring):
    """Where each entity's value comes from, in the order of the stand-ins: what the module says of itself, and what the
    app fills them by (plugin_reads.py)."""
    return [{'kind': entity.kind, **(entity.source or {})} for entity in wiring.entities]
