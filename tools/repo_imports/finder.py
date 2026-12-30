"""Import repository Python by its path, hyphens and all.

Every Python file in the repository has one module name: its path from the
repository root with `/` as `.`, `-` as `_` and `.py` dropped.
decomp/mods/lib/films/picker/xpp/generate.py is `decomp.mods.lib.films.picker.xpp.generate`.
Directories keep their hyphenated names (mod, library and firmware ids); this
finder maps an underscored name component to the hyphenated directory or file
when no directory or file has the underscored name itself.

Code never edits `sys.path` (the project's editable install puts the root on
it) and never imports a repository module by a bare name: a bare `import generate`
returns whichever of the repository's many generate.py files the process
loaded first. `python -m tools.repo_imports.check` enforces both
(tools/repo_imports/README.md).

The package `__init__.py` of each tree that has hyphenated directories
(decomp/mods, decomp/firmwares, firmware, research, lab) installs the finder, so it is active
for tests, scripts and `python -m` alike once the root is importable.
"""
import importlib.abc
import importlib.machinery
import importlib.util
import os
from pathlib import Path
import sys

ROOT = Path(os.environ.get("FUJIMOD_NINJA_ROOT") or Path(__file__).resolve().parents[2]).resolve()


class HyphenatedFinder(importlib.abc.MetaPathFinder):
    """Find `a_b` as the repository directory or file `a-b` inside its parent package."""

    def find_spec(self, name, path, target=None):
        tail = name.rpartition('.')[2]
        if path is None or '_' not in tail:
            return None
        hyphenated = tail.replace('_', '-')
        for entry in path:
            parent = Path(entry)
            # A checkout reached through a symlink puts its unresolved root on
            # sys.path; ROOT is resolved.
            if not parent.resolve().is_relative_to(ROOT):
                continue
            directory = parent / hyphenated
            if directory.is_dir():
                initializer = directory / '__init__.py'
                if initializer.is_file():
                    return importlib.util.spec_from_file_location(
                        name, initializer, submodule_search_locations=[str(directory)])
                spec = importlib.machinery.ModuleSpec(name, None, is_package=True)
                spec.submodule_search_locations = [str(directory)]
                return spec
            module = parent / (hyphenated + '.py')
            if module.is_file():
                return importlib.util.spec_from_file_location(name, module)
        return None


def install():
    """Append the finder once; the standard path finder still answers first."""
    if not any(isinstance(finder, HyphenatedFinder) for finder in sys.meta_path):
        sys.meta_path.append(HyphenatedFinder())
