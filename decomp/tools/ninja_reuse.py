"""Keep restored Ninja outputs whose inputs arrive after the restore.

PR CI restores the outputs of main's build into a fresh checkout and gives
each recorded leaf input whose content is unchanged a fixed old time, so
Ninja keeps what was built from it (tools/ci/build_cache.py). Some inputs are
not there yet at that moment: a firmware unit is unpacked when a build first
asks for it, a Git LFS file is still its pointer, a generated source is
written by the request that needs it. Each arrives with a fresh time, and
Ninja would rebuild everything that reads it although its content is the one
main built from.

build_cache first unpacks the recorded firmware maps and fills their LFS
files; those never reach this list. Anything it cannot produce stays in a
pending list named in X70_NINJA_REUSE_PENDING. Every Ninja request calls
settle() once its inputs are in place and before Ninja reads their times: an
input whose content now matches its recorded fingerprint gets the fixed time
and leaves the list. One that arrives with other content keeps its time, so
what reads it builds again.
"""
from __future__ import annotations

import hashlib
import os
import subprocess
import tempfile
from pathlib import Path

PENDING_ENV = 'X70_NINJA_REUSE_PENDING'
# Every reused leaf input gets this time, 2000-01-01 00:00:00 UTC.
REUSED_TIME = 946684800


def listed(directory: Path) -> list[str]:
    """A directory's entry names, without those Git ignores: a build leaves
    caches and outputs in source folders that a fresh checkout lacks."""
    names = sorted(os.listdir(directory))
    if not names:
        return names
    checked = subprocess.run(['git', 'check-ignore', '-z', '--stdin'], cwd=directory, capture_output=True,
                             input=b''.join(os.fsencode(name) + b'\0' for name in names))
    # Exit status 1 means none is ignored; 128 means no repository holds it.
    if checked.returncode not in (0, 1):
        return names
    ignored = {os.fsdecode(name) for name in checked.stdout.split(b'\0') if name}
    return [name for name in names if name not in ignored]


def _git_records(root: Path, *arguments: str, stdin: bytes | None = None, accepted=(0,)) -> list[str] | None:
    """One Git command's NUL-terminated output records, or None when Git refuses."""
    try:
        done = subprocess.run(['git', *arguments], cwd=root, capture_output=True, input=stdin)
    except OSError:
        return None
    if done.returncode not in accepted:
        return None
    return [os.fsdecode(record) for record in done.stdout.split(b'\0') if record]


def _work_tree(directory: Path, found: dict[Path, Path | None]) -> Path | None:
    """The nearest directory at or above this one with a .git entry: where Git looks for its work tree."""
    visited = []
    root = None
    for candidate in (directory, *directory.parents):
        if candidate in found:
            root = found[candidate]
            break
        visited.append(candidate)
        if (candidate / '.git').exists():
            root = candidate
            break
    for candidate in visited:
        found[candidate] = root
    return root


def _tracked(root: Path) -> dict[str, set[str]] | None:
    """Each directory's entry names that lead to a tracked file, by the directory's name in the work tree."""
    paths = _git_records(root, 'ls-files', '-z')
    if paths is None:
        return None
    entries: dict[str, set[str]] = {'': set()}
    for path in paths:
        directory, _, name = path.rpartition('/')
        while (names := entries.get(directory)) is None:
            entries[directory] = {name}
            directory, _, name = directory.rpartition('/')
        names.add(name)
    return entries


def listings(directories) -> dict[Path, list[str]]:
    """`listed` for many directories, with the same answers.

    `listed` starts Git once a directory, and `git check-ignore` looks every
    name it is given up in the index: 14 ms a directory and 1.3 ms a name with
    this repository's 148,000 index entries, 0.3 s for a mod folder of 230
    entries. That was 97 % of PR CI's "Reuse the restored build" step, a
    median of 1,419 s over 101 jobs on 2026-12-14 and 15 (issue 3883).

    Here Git lists each work tree's tracked files once; a tracked name is
    never reported as ignored. The other names of all its directories are
    asked about together and without the index, which holds none of them.
    A directory Git cannot answer for this way is listed by `listed`.
    """
    roots: dict[Path, Path | None] = {}
    trees: dict[Path, dict[str, set[str]] | None] = {}
    found: dict[Path, list[str]] = {}
    alone, held = [], []
    for directory in directories:
        try:
            names = sorted(os.listdir(directory))
        except OSError:
            continue
        # Git finds the work tree from where the directory really is.
        real = Path(os.path.realpath(directory))
        root = _work_tree(real, roots)
        if root is not None and root not in trees:
            trees[root] = _tracked(root)
        tracked = trees.get(root)
        if not names:
            found[directory] = names
        elif tracked is None:
            alone.append(directory)
        else:
            prefix = '' if real == root else f'{real.relative_to(root).as_posix()}/'
            held.append((directory, root, prefix, names, tracked.get(prefix[:-1], ())))
    untracked: dict[Path, list[str]] = {}
    for directory, root, prefix, names, kept in held:
        untracked.setdefault(root, []).extend(prefix + name for name in names if name not in kept)
    ignored: dict[Path, set[str] | None] = {}
    for root, paths in untracked.items():
        # Exit status 1 means none is ignored.
        found_ignored = _git_records(root, 'check-ignore', '-z', '--stdin', '--no-index', accepted=(0, 1),
                                     stdin=b''.join(os.fsencode(path) + b'\0' for path in paths)) if paths else []
        ignored[root] = None if found_ignored is None else set(found_ignored)
    for directory, root, prefix, names, kept in held:
        dropped = ignored[root]
        if dropped is None:
            alone.append(directory)
        else:
            found[directory] = [name for name in names if name in kept or prefix + name not in dropped]
    for directory in alone:
        try:
            found[directory] = listed(directory)
        except OSError:
            continue
    return found


def directory_fingerprint(names: list[str]) -> str:
    """A directory's fingerprint, from its listed entry names."""
    return 'dir:' + hashlib.sha256('\0'.join(names).encode()).hexdigest()


def fingerprint(path: Path) -> str | None:
    """A file's SHA-256, a directory's SHA-256 over its sorted entry names
    that Git does not ignore, or None."""
    try:
        if path.is_dir():
            return directory_fingerprint(listed(path))
        with path.open('rb') as file:
            return 'file:' + hashlib.file_digest(file, 'sha256').hexdigest()
    except OSError:
        return None


def mark_reused(path: Path) -> bool:
    """Give path the fixed time; False where the file system refuses."""
    try:
        os.utime(path, (REUSED_TIME, REUSED_TIME))
    except PermissionError:
        # A read-only system header has kept its installed time, which is
        # older than any output.
        return False
    return True


def write_pending(pending: Path, expected: dict[Path, str]) -> None:
    """Replace the pending list with these inputs and their recorded fingerprints."""
    pending.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile('w', dir=pending.parent, prefix=pending.name + '.', delete=False) as file:
        file.write(''.join(f'{value}\t{path}\n' for path, value in sorted(expected.items())))
    os.replace(file.name, pending)


def read_pending(pending: Path) -> dict[Path, str]:
    try:
        lines = pending.read_text().splitlines()
    except OSError:
        return {}
    return {Path(path): value for value, path in (line.split('\t', 1) for line in lines)}


def seen_path(pending: Path) -> Path:
    """Where settle() keeps each pending input's state when it last compared it."""
    return pending.with_name(pending.name + '.seen')


def _state(path: Path) -> str:
    """What tells a pending input has changed since it was last compared."""
    try:
        status = path.stat()
    except OSError:
        return 'missing'
    return f'{status.st_ino}:{status.st_size}:{status.st_mtime_ns}'


def _read_seen(pending: Path) -> dict[Path, str]:
    try:
        lines = seen_path(pending).read_text().splitlines()
    except OSError:
        return {}
    return {Path(path): state for state, path in (line.split('\t', 1) for line in lines)}


def settle(environment=None) -> int:
    """Give the fixed time to each pending input that now holds its recorded
    content; returns how many. Several requests may settle at once: the time
    is the same whoever sets it, and an input another request has already
    taken off the list is only compared again.

    Every Ninja request calls this, and a pull request that changes much of
    the build leaves a thousand inputs pending for good: a changed file never
    takes its recorded content. So an input is compared once for each state
    it is found in (missing, or a file or directory's inode, size and time).
    Hashing every pending file and asking Git about every pending directory on
    each request took a build edge from seconds to a quarter of an hour.
    The first request still has them all to compare, and the workers of a check
    each make one, so it asks Git about the directories together (`listings`).
    """
    name = (os.environ if environment is None else environment).get(PENDING_ENV)
    if not name:
        return 0
    pending = Path(name)
    expected = read_pending(pending)
    seen = _read_seen(pending)
    compared = {}
    arrived = []
    found = {path: state for path in expected if seen.get(path) != (state := _state(path))}
    names = listings([path for path, state in found.items() if state != 'missing' and path.is_dir()])
    for path, state in found.items():
        value = (directory_fingerprint(names[path]) if path in names else
                 None if state == 'missing' else fingerprint(path))
        if value == expected[path]:
            arrived.append(path)
        else:
            compared[path] = state
    for path in arrived:
        mark_reused(path)
    if arrived:
        write_pending(pending, {path: value for path, value in expected.items() if path not in arrived})
    if arrived or compared:
        states = {path: state for path, state in {**seen, **compared}.items()
                  if path in expected and path not in arrived}
        write_pending(seen_path(pending), states)
    return len(arrived)
