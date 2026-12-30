"""Which tracked Python modules a FujiMod build actually executes.

A build's input identity covers the bytes it reads, and a Python file is worth
hashing only when a build can run it. This module computes that set from the
working tree: the transitive imports of the build entry points, plus every
`-m tools.<module>` command the reached code launches, iterated to a fixed
point. A script that only launches a build (a stage runner that records the
command line in a progress record) is not a build input, so editing it does not
move a body's fingerprint.

Resolution is static and resolves names against the checkout, so an import this
cannot follow is left out rather than guessed. `tools/build_input_scope` is not
itself a build input; the fingerprint reads it, and no build imports it.
"""
import ast
from functools import cache
from pathlib import Path
import subprocess

ENTRY_POINTS = (
    'tools/build_fujimod.py',       # bundle build and image assembly
    'tools/build_input_scope.py',   # this scope, imported by the bundle build
    'tools/bringup/mod_target.py',  # mod target regeneration
    'tools/bringup/mod_build.py',   # bundle build runner
)
SCANNED = 'tools'
LAUNCH = '-m'


def _module_file(name, index):
    """The file a module name resolves to: a module, a package, or a runnable package."""
    if name in index:
        return name
    base = name.replace('.', '/')
    for candidate in (base + '.py', base + '/__init__.py'):
        if candidate in index:
            return candidate
    return None


def _package_chain(name, index):
    """Every package `__init__` executed while importing `name`."""
    parts = name.split('/')[:-1]
    return ['/'.join(parts[:depth]) + '/__init__.py' for depth in range(1, len(parts) + 1)
            if '/'.join(parts[:depth]) + '/__init__.py' in index]


def _relative_name(node, source):
    package = source.rsplit('/', 1)[0].split('/')
    if not node.level:
        return node.module
    if node.level > len(package):
        return None
    base = package[:len(package) - node.level + 1]
    return '.'.join(base + ([node.module] if node.module else []))


def _names_after_launch(values):
    """The module names a command's string arguments pass to `-m`."""
    return [values[position + 1] for position, value in enumerate(values)
            if value == LAUNCH and position + 1 < len(values)]


def _targets(tree, source, index):
    """Tracked module files a source file imports or launches."""
    found = set()

    def add(name):
        target = _module_file(name, index)
        if target is None:
            return
        found.add(target)
        if target.endswith('/__init__.py'):
            # `-m package` runs its `__main__`, which an `import` does not.
            main = target[:-len('__init__.py')] + '__main__.py'
            if main in index:
                found.add(main)

    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            for alias in node.names:
                add(alias.name)
        elif isinstance(node, ast.ImportFrom):
            stem = _relative_name(node, source)
            if not stem:
                continue
            # A namespace package has no `__init__`, so the stem need not resolve
            # for `from tools import x` to name a real module.
            base = _module_file(stem, index)
            for alias in node.names:
                target = _module_file(stem + '.' + alias.name, index)
                if target:
                    add(target)
                elif base:
                    add(stem)
            if base:
                add(stem)
        elif isinstance(node, (ast.Call, ast.List, ast.Tuple)):
            elements = node.args if isinstance(node, ast.Call) else node.elts
            values = [item.value for item in elements
                      if isinstance(item, ast.Constant) and isinstance(item.value, str)]
            for name in _names_after_launch(values):
                add(name)
    return found


def _tracked_python(root):
    """The checkout's tracked Python files under `tools`, in repository order.

    Generated build trees live under `tools/bringup/build` and hold tens of
    thousands of Python files; only tracked sources can be a build's inputs."""
    output = subprocess.check_output(['git', 'ls-files', '-z', '--', SCANNED],
                                     cwd=root).split(b'\0')
    return [name.decode() for name in output if name.endswith(b'.py')]


@cache
def module_closure(repository=None):
    """Tracked `tools/**` module files the FujiMod builds execute."""
    root = Path(repository or Path(__file__).resolve().parents[1])
    index = {name: root/name for name in _tracked_python(root)}
    reached = set()
    pending = list(ENTRY_POINTS)
    while pending:
        name = pending.pop()
        if name not in index or name in reached:
            continue
        reached.add(name)
        pending.extend(_package_chain(name, index))
        try:
            tree = ast.parse(index[name].read_text())
        except (SyntaxError, UnicodeDecodeError, OSError):
            # A file this checkout cannot parse is not imported by a successful
            # build run either; leave it out rather than guessing.
            continue
        pending.extend(_targets(tree, name, index))
    return frozenset(reached)
