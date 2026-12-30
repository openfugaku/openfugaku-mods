"""Stop tests from starting prepared C builds when the build preparation is off.

`X70_TEST_BUILDS=off` keeps PR CI's shared-build producer and artifact out of
the test lanes. The pytest collection hook in `decomp/tools/ninja_pytest.py`
skips declared build targets. This module covers a test that asks for the
shared build root directly: the top-level builders skip instead of compiling.

A temporary output root does not make an installable mod image a small C
check. Guard image executors independently of that root. Standalone object,
host C and noninstallable probe graphs may still use their own scratch roots.
"""
import functools
import importlib.abc
import os
import sys

from decomp.mods.lib.tests import build_mode


def image_requested_by_test():
    """Enforce the requesting test's policy even in an ordinary Python child."""
    if os.environ.get('PYTEST_CURRENT_TEST'):
        build_mode.skip_or_fail()


BUILDERS = (
    ('decomp.tools.mod_ninja', 'build'),
    ('decomp.tools.mod_ninja', '_build_arm32'),
    ('decomp.tools.mod_ninja_aarch64', 'build'),
    ('decomp.tools.mod_ninja_arm32_emulator', 'build'),
    ('decomp.tools.mod_ninja_check', 'build'),
    ('decomp.tools.mod_ninja_diagnostic', 'build'),
    ('decomp.tools.mod_ninja_probe', 'build'),
    ('decomp.tools.mod_ninja_xpp', 'build'),
    ('decomp.tools.mod_ninja_xpp', '_build_selection'),
)


IMAGE_EXECUTORS = frozenset((
    ('decomp.tools.mod_ninja', '_build_arm32'),
    ('decomp.tools.mod_ninja_xpp', '_build_selection'),
))


# These backends validate admission before creating their image workspace.
# Guarding that boundary keeps invalid-request tests cheap and meaningful.
IMAGE_WORKSPACES = (
    ('decomp.tools.mod_ninja_aarch64', 'NinjaWorkspace'),
    ('decomp.tools.mod_ninja_arm32_emulator', 'NinjaWorkspace'),
)


def guard_workspace(workspace):
    @functools.wraps(workspace)
    def guarded(*args, **kwargs):
        build_mode.skip_or_fail()
        return workspace(*args, **kwargs)

    guarded.__x70_test_build_guard__ = True
    return guarded


def guard_build(builder, *, image_executor=False, prepared_root=True):
    """Guard shared build roots and actual image execution separately."""
    @functools.wraps(builder)
    def guarded(*args, **kwargs):
        request = args[0] if args else kwargs.get('request')
        headers_only = (kwargs.get('asset_bundle_only') is not None
                        or kwargs.get('command_sources') is not None or kwargs.get('commands_only'))
        if image_executor and headers_only:
            return builder(*args, **kwargs)
        installable = image_executor and not (getattr(request, 'compile_only', False) or kwargs.get('compile_only'))
        if installable or (prepared_root and kwargs.get('root') is None):
            build_mode.skip_or_fail()
        return builder(*args, **kwargs)

    guarded.__x70_test_build_guard__ = True
    return guarded


def _guard(module, images_only):
    """Wrap the builders and image workspaces ``module`` defines."""
    for module_name, attribute in BUILDERS:
        if module_name != module.__name__ or (images_only and (module_name, attribute) not in IMAGE_EXECUTORS):
            continue
        builder = getattr(module, attribute)
        if not getattr(builder, '__x70_test_build_guard__', False):
            setattr(module, attribute, guard_build(builder,
                image_executor=(module_name, attribute) in IMAGE_EXECUTORS,
                prepared_root=not images_only))

    for module_name, attribute in IMAGE_WORKSPACES:
        if module_name != module.__name__:
            continue
        workspace = getattr(module, attribute)
        if not getattr(workspace, '__x70_test_build_guard__', False):
            setattr(module, attribute, guard_workspace(workspace))


# Builder modules not imported yet, and whether each gets the image policy only.
_PENDING = {}


class _GuardingLoader(importlib.abc.Loader):
    """A builder module's own loader, which guards the module once it has run."""

    def __init__(self, loader):
        self._loader = loader

    def __getattr__(self, name):
        return getattr(self._loader, name)

    def create_module(self, spec):
        return self._loader.create_module(spec)

    def exec_module(self, module):
        self._loader.exec_module(module)
        if module.__name__ in _PENDING:
            _guard(module, _PENDING.pop(module.__name__))


class _GuardingFinder(importlib.abc.MetaPathFinder):
    """Guard a builder module when something first imports it."""

    def find_spec(self, name, path, target=None):
        if name not in _PENDING:
            return None
        for finder in sys.meta_path:
            find = getattr(finder, 'find_spec', None)
            spec = None if finder is self or find is None else find(name, path, target)
            if spec is not None:
                if spec.loader is not None:
                    spec.loader = _GuardingLoader(spec.loader)
                return spec
        return None


def install(*, images_only=False):
    """Guard every top-level mod builder; safe to call more than once.

    A builder module already imported is guarded now and any other when it is
    first imported, so a test run that builds nothing loads none of them.
    """
    if not build_mode.disabled():
        return
    for module_name in dict.fromkeys(name for name, _ in (*BUILDERS, *IMAGE_WORKSPACES)):
        if module_name in sys.modules:
            _guard(sys.modules[module_name], images_only)
        else:
            # The whole policy includes the image policy.
            _PENDING[module_name] = images_only and _PENDING.get(module_name, True)
    if not any(isinstance(finder, _GuardingFinder) for finder in sys.meta_path):
        sys.meta_path.insert(0, _GuardingFinder())


def install_cli():
    """Carry pytest's image policy into a CLI child, leaving standalone use alone."""
    if os.environ.get('PYTEST_CURRENT_TEST'):
        install(images_only=True)
