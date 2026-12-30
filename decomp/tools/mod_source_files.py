"""Walk maintained mod inputs without descending into build output."""
from bisect import bisect_left
from functools import lru_cache
import os
from pathlib import Path
import subprocess


EXCLUDED_DIRECTORIES = {
    '.git', '__pycache__', 'gen', 'out', 'tests', 'walkthroughs',
    'build', '.tools', 'target', 'node_modules', '.venv',
}


def source_files(directory, pattern, *, excluded=EXCLUDED_DIRECTORIES):
    directory = Path(directory)
    if not directory.is_dir():
        return
    for parent, directories, filenames in directory.walk():
        directories[:] = sorted(set(directories) - excluded)
        for name in sorted(filenames):
            path = parent / name
            if path.match(pattern) and path.is_file():
                yield path


def _checkout_root(directory):
    for parent in (directory, *directory.parents):
        if (parent / ".git").exists():
            return parent
    return None


@lru_cache(maxsize=8)
def _listing(checkout):
    """Paths Git includes in one checkout: tracked and untracked, not ignored."""
    completed = subprocess.run(
        ["git", "-C", os.fspath(checkout), "ls-files", "-z", "--cached", "--others",
         "--exclude-standard"], capture_output=True, check=False)
    if completed.returncode:
        return None
    return tuple(os.path.join(checkout, name) for name in
                 completed.stdout.decode("utf-8", "surrogateescape").split("\0") if name)


def repository_files(directory):
    """Paths Git includes under `directory`, or None outside a work tree.

    The result is cached for the process: one configure pass reads the same
    checkout repeatedly, and sources do not change while it builds a graph.
    """
    directory = Path(directory).resolve()
    checkout = _checkout_root(directory)
    listing = _listing(checkout) if checkout is not None else None
    if listing is None:
        return None
    prefix = os.fspath(directory) + os.sep
    start = bisect_left(listing, prefix)
    found = []
    for name in listing[start:]:
        if not name.startswith(prefix):
            break
        found.append(Path(name))
    return found


def visible_directories(directories, *, root):
    """The directories among `directories` that hold a path Git includes.

    A directory outside `root` is kept, since Git cannot describe it. This
    removes ignored build output and directories that only hold ignored files
    from a scan's observations.
    """
    root = Path(root).resolve()
    requested = {Path(directory).resolve() for directory in directories}
    checkout = _checkout_root(root)
    listing = _listing(checkout) if checkout is not None else None
    if listing is None:
        return requested
    visible = set()
    for directory in requested:
        prefix = os.fspath(directory) + os.sep
        index = bisect_left(listing, prefix)
        if index < len(listing) and listing[index].startswith(prefix):
            visible.add(directory)
    return visible | (requested - {d for d in requested if d.is_relative_to(root)})


def record_directory(inputs, directory, names, *, root):
    """Record a walked directory as a graph input when it holds files.

    A graph input is a path whose change invalidates the saved graph. The walk
    root is always recorded, so a new entry beside the ones it already holds
    still counts; a directory under it is recorded only when the walk found
    files in it, because one working tree may keep an empty directory that
    another does not."""
    if inputs is None:
        return
    directory = Path(directory)
    if names or directory == Path(root):
        # A walk root that does not exist (a component's include/ before it has
        # one) would make every saved graph stale. Its creation changes the
        # nearest existing parent, so that directory stands in for it.
        while not directory.exists() and directory != directory.parent:
            directory = directory.parent
        inputs.add(directory)
