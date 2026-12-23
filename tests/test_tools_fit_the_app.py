"""The tools and the diagnostics call the app's functions as they are: every name they take from a module of
screen_manager/app exists there, and every call of one of its functions fits what the function takes.

They run by hand and seldom (a render of a board takes minutes), so nothing else notices when a function they use gets
another name or another argument."""
import ast
import importlib
import inspect
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / 'screen_manager/app'
sys.path[:0] = [str(APP), str(ROOT / 'diagnostics')]
# With them send_layout, which hands the app's functions on to the renders.
MODULES = {path.stem for path in APP.glob('*.py')} | {path.parent.name for path in APP.glob('*/__init__.py')} | {'send_layout'}
CALLERS = sorted([*ROOT.glob('tools/**/*.py'), *ROOT.glob('diagnostics/*.py')])


def taken(tree):
    """What a file takes from the app: {the name it uses: the module or the thing in it}, and the names that are not there."""
    names, missing = {}, []
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            names.update({alias.asname or alias.name: importlib.import_module(alias.name)
                          for alias in node.names if alias.name in MODULES})
        elif isinstance(node, ast.ImportFrom) and not node.level and (node.module or '').split('.')[0] in MODULES:
            module = importlib.import_module(node.module)
            for alias in node.names:
                if hasattr(module, alias.name):
                    names[alias.asname or alias.name] = getattr(module, alias.name)
                else:
                    missing.append(f'line {node.lineno}: {node.module} has no {alias.name}')
    return names, missing


def fits(function, call):
    """Why a call does not fit the function, or None. One that spreads a list or a dict is held to what it does say."""
    spread = any(isinstance(arg, ast.Starred) for arg in call.args) or any(word.arg is None for word in call.keywords)
    signature = inspect.signature(function)
    given = [arg for arg in call.args if not isinstance(arg, ast.Starred)]
    try:
        (signature.bind_partial if spread else signature.bind)(*given, **{word.arg: word.value for word in call.keywords if word.arg})
    except (TypeError, ValueError) as error:
        return str(error)


def faults(path):
    tree = ast.parse(path.read_text())
    names, missing = taken(tree)
    modules = {name: value for name, value in names.items() if inspect.ismodule(value)}
    for node in ast.walk(tree):
        if isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name) and node.value.id in modules \
                and not hasattr(modules[node.value.id], node.attr):
            missing.append(f'line {node.lineno}: {node.value.id} has no {node.attr}')
        if not isinstance(node, ast.Call):
            continue
        called = None
        if isinstance(node.func, ast.Name):
            called = names.get(node.func.id)
        elif isinstance(node.func, ast.Attribute) and isinstance(node.func.value, ast.Name):
            called = getattr(modules.get(node.func.value.id), node.func.attr, None)
        if inspect.isfunction(called) and (why := fits(called, node)):
            missing.append(f'line {node.lineno}: {called.__name__}: {why}')
    return missing


class ToolsFitTheApp(unittest.TestCase):
    def test_every_name_and_call_of_the_app_in_a_tool_fits(self):
        for path in CALLERS:
            with self.subTest(str(path.relative_to(ROOT))):
                self.assertEqual(faults(path), [])


if __name__ == '__main__':
    unittest.main()
