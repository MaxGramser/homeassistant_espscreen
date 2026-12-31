"""What a plugin of a repository adds to a screen's YAML (docs/PLUGINS.md): its package and its components, pinned to one
commit. A screen's plugins file (plugins/files.py) and the firmware GitHub builds ahead (tools/prebuilt.py) both take it
from here, so a prebuilt screen and its next build at home have the same plugins the same way. Standard library only.
"""
import json


def parts_on(manifest, chosen, features):
    """The parts that are built: those of `chosen` (their ids) on a screen that has what they need, as a voice answering
    out loud needs a speaker."""
    return [part for part in manifest.get('parts') or [] if part['id'] in chosen and set(part.get('features') or []) <= set(features)]


def usual_parts(manifest):
    """The ids of the parts a plugin proposes to a screen that gets it."""
    return [part['id'] for part in manifest.get('parts') or [] if part.get('default')]


def from_git(plugin, version, repo, ref, path, parts=(), variables=None):
    """([lines under `packages:`], [lines under `external_components:`]) of one plugin at one commit."""
    folder = '' if path in ('', '.') else path.rstrip('/') + '/'
    packages = [f'  plugin_{plugin}:', f'    url: {repo}', f'    ref: {ref}  # {plugin} {version}',
                '    refresh: never', '    files:', f'      - path: {folder}plugin.yaml']
    if variables:
        packages.append(f'        vars: {json.dumps(variables)}')
    packages += [f'      - path: {folder}{part["file"]}' for part in parts]
    return packages, ['  - source:', '      type: git', f'      url: {repo}', f'      ref: {ref}',
                      f'      path: {folder}components', '    refresh: never']
