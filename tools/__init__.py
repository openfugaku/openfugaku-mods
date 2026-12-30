"""Repository tooling package.

In a sparse checkout it also refuses to import a repository module the
checkout leaves out. A Claude session's home (``tools/workspace/claude_worktree.py``)
is a sparse checkout that shares the main checkout's Python environment, whose
``.pth`` file puts the main checkout's root on ``sys.path``. A module the home
leaves out would load from the main checkout when its package is a namespace
such as ``decomp``, and run against the main checkout's files, or fail as a
bare ``No module named``. ``LeftOutFinder`` names the ``git sparse-checkout``
command instead. Other sparse checkouts hold this file without the rest of
``tools``, so it imports only the standard library.
"""
import importlib.abc
from pathlib import Path
import sys

WHOLE = 'GIT_LFS_SKIP_SMUDGE=1 git sparse-checkout disable'


def _git(root, *arguments):
    import subprocess
    return subprocess.run(['git', *arguments], cwd=root, capture_output=True, text=True).stdout


def git_directory(root):
    """The checkout's own git directory: ``.git``, or what a worktree's ``.git`` file names."""
    marker = Path(root) / '.git'
    if marker.is_file():
        text = marker.read_text().strip()
        if text.startswith('gitdir:'):
            return (Path(root) / text.split(':', 1)[1].strip()).resolve()
    return marker


def ever_sparse(root):
    """Whether sparse-checkout patterns were ever written for the checkout; runs no git."""
    return (git_directory(root) / 'info' / 'sparse-checkout').is_file()


def is_sparse(root):
    """Whether the checkout at ``root`` leaves files out."""
    return ever_sparse(root) and _git(root, 'config', '--type=bool', '--get',
                                      'core.sparseCheckout').strip() == 'true'


def add_command(path):
    """The command that checks out a left-out directory, or the directory holding a left-out file."""
    path = Path(path)
    if path.suffix == '.py':
        if path.parent.as_posix() == '.':
            return f'git sparse-checkout add /{path}'
        path = path.parent
    return f'git sparse-checkout add /{path.as_posix()}/'


def left_out(root, name, parents=()):
    """The repository path of module ``name`` when the sparse checkout at ``root`` leaves it out.

    ``parents`` is the parent package's search path; an entry inside ``root``
    names the directory (a hyphenated one, say) the module belongs in.
    """
    root = Path(root)
    head, _, tail = name.rpartition('.')
    directory = Path(head.replace('.', '/'))
    for entry in parents:
        if Path(entry).is_relative_to(root):
            directory = Path(entry).relative_to(root)
            break
    candidates = [(directory / stem).as_posix() + suffix
                  for stem in dict.fromkeys((tail, tail.replace('_', '-'))) for suffix in ('', '.py')]
    if any((root / candidate).exists() for candidate in candidates):
        return None
    # -t marks a file the sparse patterns leave out with S.
    for line in _git(root, 'ls-files', '-t', '--', *candidates).splitlines():
        if line.startswith('S '):
            return next(candidate for candidate in candidates
                        if line[2:] == candidate or line[2:].startswith(candidate + '/'))
    return None


class LeftOutFinder(importlib.abc.MetaPathFinder):
    """Refuse a repository module that a sparse checkout tracks and leaves out."""

    def __init__(self, root):
        self.root = Path(root)
        self._tops = None

    @property
    def tops(self):
        """The commit's top-level names; a dotted import under any other is not the repository's."""
        if self._tops is None:
            listed = _git(self.root, 'ls-tree', '--name-only', 'HEAD') if is_sparse(self.root) else ''
            self._tops = frozenset(listed.splitlines())
        return self._tops

    def find_spec(self, name, path, target=None):
        top, dot, _ = name.partition('.')
        if not dot or top not in self.tops:
            return None
        missing = left_out(self.root, name, path or ())
        if missing is None:
            return None
        raise ModuleNotFoundError(
            f'{name} ({missing}) is left out of the sparse checkout {self.root}; check it out with '
            f'`{add_command(missing)}`, or the whole tree with `{WHOLE}`', name=name)


def install(root):
    """Put the finder first, once, for a checkout that ever had sparse patterns."""
    if ever_sparse(root) and not any(type(finder).__name__ == 'LeftOutFinder' for finder in sys.meta_path):
        sys.meta_path.insert(0, LeftOutFinder(root))


install(Path(__file__).resolve().parents[1])
