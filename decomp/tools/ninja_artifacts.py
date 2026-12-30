"""Publish immutable Ninja results and resolve their generation pointers."""

import json
import fcntl
import os
from collections import OrderedDict
from pathlib import Path
import shutil
import stat
import tempfile
from threading import Lock
from uuid import uuid4

from decomp.tools.build_io import write_if_changed


_RESULT_LEASE_LIMIT = 64
_RESULT_LEASES = OrderedDict()
_RESULT_LEASES_LOCK = Lock()


def _lease_result(parent: Path):
    """Keep a request's published output alive while this process may use it.

    A collector takes the exclusive form of this lock before removing a result
    record and its generations. The descriptor stays open while it remains
    among the process's most recent results; a bounded LRU keeps the lease set
    below common descriptor limits.
    """
    parent = Path(parent).resolve()
    lease_path = parent / ".lease"
    with _RESULT_LEASES_LOCK:
        current = _RESULT_LEASES.get(parent)
        try:
            info = lease_path.stat()
        except FileNotFoundError:
            info = None
        if current is not None:
            held = os.fstat(current.fileno())
            if info is not None and (held.st_dev, held.st_ino) == (info.st_dev, info.st_ino):
                _RESULT_LEASES.move_to_end(parent)
                return current
            current.close()
            _RESULT_LEASES.pop(parent, None)
        lease = lease_path.open("a")
        fcntl.flock(lease, fcntl.LOCK_SH)
        _RESULT_LEASES[parent] = lease
        while len(_RESULT_LEASES) > _RESULT_LEASE_LIMIT:
            _, expired = _RESULT_LEASES.popitem(last=False)
            expired.close()
        return lease


def _raise(error):
    raise error


def _sealable_modes(directory):
    paths = [directory]
    for parent, subdirectories, files in os.walk(directory, onerror=_raise):
        paths.extend(Path(parent) / name for name in (*subdirectories, *files))
    modes = []
    for path in paths:
        info = path.lstat()
        if not (stat.S_ISDIR(info.st_mode)
                or (stat.S_ISREG(info.st_mode) and info.st_nlink == 1)):
            raise ValueError(f"generation must own each of its files: {path}")
        modes.append(stat.S_IMODE(info.st_mode))
    return list(zip(paths, modes, strict=True))


def _read_only_tree(directory):
    for path, mode in reversed(_sealable_modes(directory)):
        path.chmod(mode & ~0o222)


def publish_generation(staged: Path, generation: Path, result: Path) -> Path:
    """Rename a verified private tree into place, then replace the pointer.

    The caller holds the writer lease. Staging and generation must be on the
    same volume. Retain published generations so readers can keep using paths
    they resolved before a new publication.
    """
    staged = Path(staged).absolute()
    generation = Path(generation).absolute()
    result = Path(result).absolute()
    if not stat.S_ISDIR(staged.lstat().st_mode):
        raise ValueError(f"staged generation is not a directory: {staged}")
    if generation == staged or staged in generation.parents:
        raise ValueError("generation must be outside its staging directory")
    if result in (staged, generation) or staged in result.parents or generation in result.parents:
        raise ValueError("result pointer must be outside the generation")
    if os.path.lexists(generation):
        raise FileExistsError(f"generation already exists: {generation}")
    generation.parent.mkdir(parents=True, exist_ok=True)
    result.parent.mkdir(parents=True, exist_ok=True)
    if staged.parent != generation.parent:
        # Moving a directory across parents on macOS needs write permission
        # on the directory itself. Freeze the tree after it is a sibling.
        sibling = Path(tempfile.mkdtemp(prefix=".publishing-", dir=generation.parent))
        try:
            staged.replace(sibling)
        except OSError:
            sibling.rmdir()
            raise
        staged = sibling
    # Renaming a directory on macOS needs write permission on the directory
    # itself, even within one parent, so freeze it once it has its name.
    staged.rename(generation)
    _read_only_tree(generation)
    return point_result(generation, result)


def _remove_sealed_tree(directory):
    """Remove a tree sealed by _read_only_tree, reopening each directory first."""
    for parent, _, _ in os.walk(directory, onerror=_raise):
        path = Path(parent)
        path.chmod(stat.S_IMODE(path.lstat().st_mode) | stat.S_IWUSR)
    shutil.rmtree(directory)


def replace_verified_tree(staged: Path, target: Path) -> None:
    """Install a sealed private tree under the Ninja writer lease.

    Publication can clone from it again if an output member is removed.
    Readers use the separately published generations, so only the writer
    needs to see this private directory during the replacement.
    """
    if staged.parent != target.parent or staged == target:
        raise ValueError("verified stage and destination must be distinct siblings")
    _sealable_modes(staged)  # Reject unsealable trees before moving anything.
    previous = None
    if os.path.lexists(target):
        if not stat.S_ISDIR(target.lstat().st_mode):
            raise ValueError(f"verified output is not a directory: {target}")
        previous = target.with_name(f".{target.name}-{uuid4().hex}")
        # Renaming a directory on macOS needs write permission on the directory
        # itself, so reopen the sealed tree before moving it aside.
        target.chmod(stat.S_IMODE(target.lstat().st_mode) | stat.S_IWUSR)
        target.rename(previous)
    try:
        staged.rename(target)
    except OSError:
        if previous is not None:
            previous.rename(target)
            _read_only_tree(target)
        raise
    # Freeze after the rename, as in publish_generation.
    _read_only_tree(target)
    if previous is not None:
        _remove_sealed_tree(previous)


def point_result(generation: Path, result: Path) -> Path:
    """Publish the pointer to an already complete immutable generation.

    Use this to retry a pointer update after an interrupted publication.
    The caller holds the writer lease and checks the declared members.
    """
    generation = Path(generation).absolute()
    result = Path(result).absolute()
    mode = generation.lstat().st_mode
    if not stat.S_ISDIR(mode) or mode & 0o222:
        raise ValueError(f"generation is not a read-only directory: {generation}")
    if result == generation or generation in result.parents:
        raise ValueError("result pointer must be outside the generation")
    recorded = os.path.relpath(generation, result.parent)
    write_if_changed(result, json.dumps({"generation": recorded}) + "\n")
    return generation


def read_result(result: Path) -> Path:
    """Resolve a result pointer without consulting an older generation."""
    result = Path(result)
    _lease_result(result.parent)
    directory = Path(json.loads(result.read_text())["generation"])
    if not directory.is_absolute():
        directory = result.parent / directory
    if not directory.is_absolute():
        raise ValueError(f"result must name an absolute generation path: {result}")
    if not directory.is_dir():
        raise FileNotFoundError(f"published generation is missing: {directory}")
    (result.parent / ".last-used").touch()
    return directory


def clone_generation(generation: Path, destination: Path) -> Path:
    """Copy a sealed result to a private writable fixture.

    On macOS each file must be cloned on APFS. Other supported hosts copy
    bytes. Never hard-link a fixture whose contents a test will modify.
    """
    generation = Path(generation).resolve(strict=True)
    destination = Path(destination).resolve()
    mode = generation.stat().st_mode
    if not stat.S_ISDIR(mode) or mode & 0o222:
        raise ValueError(f"generation is not a read-only directory: {generation}")
    if destination == generation or generation in destination.parents:
        raise ValueError("fixture destination must be outside the generation")
    from tools.workspace.file_clone import clone_file

    def copy_member(source, target):
        clone_file(source, target)
        target = Path(target)
        target.chmod(stat.S_IMODE(target.stat().st_mode) | stat.S_IWUSR)

    shutil.copytree(generation, destination, copy_function=copy_member)
    for path, _, _ in os.walk(destination, onerror=_raise):
        directory = Path(path)
        directory.chmod(stat.S_IMODE(directory.stat().st_mode) | stat.S_IWUSR)
    return destination
