"""Whether this test run may use prepared C builds.

Shared mod-image builds are off by default for every test entry point.
`X70_TEST_BUILDS=on` explicitly enables preparation in `shared_builds.py`.
Otherwise pre-existing build-dependent tests skip immediately, a new one fails
against the frozen allowlist, and tests of small scratch inputs continue to run.
"""
import os
import functools
import inspect
import json
from pathlib import Path


ENV = 'X70_TEST_BUILDS'
OFF = 'off'
REASON = 'C test builds are disabled for this run (X70_TEST_BUILDS=off)'
NEW_REASON = ('New build-dependent test {file} requested a C build while X70_TEST_BUILDS=off. '
              'New build-dependent tests are forbidden. Remove the build dependency; '
              'the legacy allowlist is frozen and must not be expanded.')
ROOT = Path(__file__).resolve().parents[4]
ALLOWLIST = Path(__file__).with_name('build_allowlist.json')


def disabled(env=None):
    """Whether `env` (or the process environment) disables prepared builds."""
    return (os.environ if env is None else env).get(ENV, OFF) != 'on'


@functools.cache
def allowed_files():
    """The pre-existing build-dependent test files."""
    if not ALLOWLIST.is_file():
        return frozenset()
    return frozenset(json.loads(ALLOWLIST.read_text())['files'])


@functools.cache
def allowed_tests():
    """Frozen class/function identities; parameter cases share that identity."""
    if not ALLOWLIST.is_file():
        return {}
    return {name: frozenset(tests) for name, tests in json.loads(ALLOWLIST.read_text())['tests'].items()}


def _relative(value):
    try:
        path = Path(value)
        return (path if path.is_absolute() else ROOT / path).resolve().relative_to(ROOT).as_posix()
    except (OSError, ValueError):
        return None


def _identity(nodeid):
    # Inventory identities describe Python tests, not their parameter values.
    return nodeid.partition('::')[2].split('[', 1)[0]


def allowed(value, nodeid=None):
    """Check a known test identity, or its file only when none is available."""
    name = _relative(value)
    if nodeid is not None:
        return _identity(nodeid) in allowed_tests().get(name, ())
    return name in allowed_files()


def current_test():
    """The requesting test, with a file fallback before an item exists."""
    current = os.environ.get('PYTEST_CURRENT_TEST')
    if current:
        # A CLI child can have a different cwd. Pytest's inherited paths are
        # relative to this repository, and must not fall back to a helper file.
        for phase in (' (setup)', ' (call)', ' (teardown)'):
            if current.endswith(phase):
                current = current[:-len(phase)]
                break
        return _relative(current.split('::', 1)[0]), current
    frames = inspect.stack()[2:]
    for frame in frames:
        name = _relative(frame.filename)
        if name and frame.function.startswith('test_'):
            instance = frame.frame.f_locals.get('self')
            scope = (type(instance).__qualname__ + '.' + frame.function if instance is not None
                     else frame.frame.f_code.co_qualname)
            return name, name + '::' + scope.replace('.', '::')
    for frame in frames:
        name = _relative(frame.filename)
        if name and (Path(name).name.startswith('test_') or Path(name).name == 'conftest.py'):
            return name, None
    for frame in frames:
        name = _relative(frame.filename)
        if name in allowed_files():
            return name, None
    return None, None


def skip_or_fail(file=None, env=None):
    """Skip a pre-existing build test, or fail a new one, when builds are disabled."""
    if not disabled(env):
        return
    import pytest

    name, nodeid = current_test()
    if nodeid is None and file is not None:
        name = _relative(file)
    if name is not None and allowed(name, nodeid):
        # A module may ask for a build while it imports, before pytest has an
        # item to skip; skip that module instead of turning collection into an error.
        pytest.skip(REASON, allow_module_level=True)
    pytest.fail(NEW_REASON.format(file=nodeid or name or '<unknown>'), pytrace=False)
