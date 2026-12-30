"""Keep a Ninja workspace's files while a process may still read them.

A build holds its workspace's `.lock` only while Ninja runs, then hands out
paths into the workspace: objects, generated headers, compile directories. The
process that got them keeps a shared lock on `.readers` until it exits, and a
collector removes nothing from a workspace without the exclusive form of it.
"""
try:
    import fcntl
except ImportError:  # Windows has no shared file lock, and no collector runs there.
    fcntl = None
import os
from pathlib import Path
from threading import Lock

READERS = '.readers'
_OPEN_FILES = 4096
_HELD = {}
_GUARD = Lock()


def _allow_open_files():
    """One descriptor stays open per workspace; macOS shells start at 256."""
    import resource

    soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    wanted = _OPEN_FILES if hard == resource.RLIM_INFINITY else min(_OPEN_FILES, hard)
    if soft != resource.RLIM_INFINITY and soft < wanted:
        resource.setrlimit(resource.RLIMIT_NOFILE, (wanted, hard))


def hold(workspace):
    """Keep everything in `workspace` until this process exits.

    The caller holds the workspace's `.lock`, or checks that the files it wants
    exist after this returns: a collector may have removed them just before.
    """
    if fcntl is None:
        return
    path = Path(workspace).resolve() / READERS
    with _GUARD:
        held = _HELD.get(path)
        if held is not None:
            try:
                if os.path.samestat(os.fstat(held.fileno()), path.stat()):
                    return
            except FileNotFoundError:
                pass
            _HELD.pop(path).close()
        if not _HELD:
            _allow_open_files()
        while True:
            lease = path.open('a')
            fcntl.flock(lease, fcntl.LOCK_SH)
            try:
                if os.path.samestat(os.fstat(lease.fileno()), path.stat()):
                    break
            except FileNotFoundError:
                pass
            lease.close()
        _HELD[path] = lease


def hold_containing(path):
    """`hold` the workspace a recorded path is in, if it is in one."""
    path = Path(path).resolve()
    for parent in path.parents:
        if (parent / '.lock').is_file():
            try:
                hold(parent)
            except FileNotFoundError:
                pass  # The whole workspace is gone, and the path with it.
            return
