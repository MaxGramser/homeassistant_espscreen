"""ESPHome's secrets.yaml, read as ESPHome reads it, and the values of a build its log must not show.
tests/test_wifi_reuse.py, tests/test_build_env.py."""
from pathlib import Path

import yaml


def _secrets_loader(text, folder, depth):
    class Loader(yaml.SafeLoader):
        def flatten_mapping(self, node):
            for index, (key, value) in enumerate(node.value):
                if key.tag == 'tag:yaml.org,2002:merge' and value.tag == '!include':
                    node.value[index] = (key, _included_secrets(folder, self.construct_scalar(value), depth, value.start_mark))
            super().flatten_mapping(node)
    # A key whose whole value is an include is no secret this app can use: it reads as missing, never as an error.
    Loader.add_constructor('!include', lambda loader, node: None)
    return Loader(text)


def _included_secrets(folder, name, depth, mark):
    if depth >= 4:
        raise yaml.constructor.ConstructorError(None, None, 'secrets include each other too deep', mark)
    path = Path(folder) / name
    try:
        loader = _secrets_loader(path.read_text(), path.parent, depth + 1)
    except (OSError, UnicodeError) as error:
        raise yaml.constructor.ConstructorError(None, None, f'cannot read the included {name} ({error})', mark) from None
    try:
        root = loader.get_single_node()
        if root is None:
            return yaml.MappingNode('tag:yaml.org,2002:map', [])
        if not isinstance(root, yaml.MappingNode):
            raise yaml.constructor.ConstructorError(None, None, f'the included {name} is not a list of keys', mark)
        loader.flatten_mapping(root)   # its own includes, counted from its own folder
        return root
    finally:
        loader.dispose()


def read_secrets(text, folder):
    """ESPHome's secrets.yaml as ESPHome reads it. A file may take its keys from another one with
    `<<: !include ../secrets.yaml`, one file of secrets for Home Assistant and ESPHome (GitHub #351); a key of its own
    wins over an included one. `folder` is where the file stands, which an include counts from. Raises yaml.YAMLError
    for text that is not YAML, an include that cannot be read, or includes more than four deep."""
    loader = _secrets_loader(text, folder, 0)
    try:
        return loader.get_single_data()
    finally:
        loader.dispose()


def secret_values(texts, secrets):
    """The values a build's log must not show: in each of `texts` (the screen's YAML and its override) what stands under
    a key that names a secret and what stands in a list, and every value of `secrets`, the text of secrets.yaml. Read
    without executing YAML tags."""
    found = set()

    def collect(node):
        if isinstance(node, yaml.ScalarNode):
            if node.value:
                found.add(node.value)
        elif isinstance(node, yaml.SequenceNode):
            for child in node.value:
                collect(child)
        elif isinstance(node, yaml.MappingNode):
            for key, value in node.value:
                if key.value in ('password', 'key', 'ssid', 'token') or not isinstance(value, yaml.ScalarNode):
                    collect(value)

    for text in texts:
        collect(yaml.compose(text))
    every = yaml.compose(secrets)
    for _, value in every.value if isinstance(every, yaml.MappingNode) else ():
        collect(value)
    return found
