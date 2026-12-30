"""Lock-aware eviction for content-addressed Focalized UI cache entries."""
from collections.abc import Callable, Iterable
from contextlib import contextmanager
import fcntl
import os
from pathlib import Path
import shutil


KEEP_CACHE_ENTRIES = 3


def entry_lock_path(entry: Path) -> Path:
    """Return the lock path shared by writers and cache eviction."""
    entry = Path(entry)
    return entry.with_name(f".{entry.name}.lock")


@contextmanager
def locked_cache_entry(entry: Path):
    """Hold an exclusive lock for one cache entry."""
    entry = Path(entry)
    lock_path = entry_lock_path(entry)
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    with lock_path.open("a+b") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        yield


def mark_cache_entry_used(entry: Path) -> None:
    """Update an entry's directory timestamp as its last-use marker."""
    entry = Path(entry)
    if entry.is_dir():
        os.utime(entry, None)


def use_cache_entry(entry: Path) -> bool:
    """Mark an existing entry as used while excluding concurrent eviction."""
    entry = Path(entry)
    with locked_cache_entry(entry):
        if not entry.is_dir():
            return False
        mark_cache_entry_used(entry)
        return True


def _try_lock_entry(entry: Path):
    lock_path = entry_lock_path(entry)
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    lock = lock_path.open("a+b")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        lock.close()
        return None
    return lock


def evict_cache_entries(
        current: Path, *,
        candidates: Callable[[], Iterable[Path]],
        eviction_lock: Path,
        keep: int = KEEP_CACHE_ENTRIES) -> tuple[Path, ...]:
    """Keep the most recently used entries and skip entries held by a lock.

    ``candidates`` is evaluated under the kind-wide eviction lock so concurrent
    publishers cannot make pruning decisions from stale directory listings.
    Entry locks use the sibling ``.<entry-name>.lock`` convention.
    """
    if keep < 1:
        raise ValueError("At least one cache entry must be retained")

    current = Path(current)
    eviction_lock = Path(eviction_lock)
    eviction_lock.parent.mkdir(parents=True, exist_ok=True)
    with eviction_lock.open("a+b") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        entries = {
            Path(candidate) for candidate in candidates()
            if Path(candidate).is_dir()
        }
        if current.is_dir():
            entries.add(current)

        newest = sorted(
            entries,
            key=lambda entry: (entry.stat().st_mtime_ns, str(entry)),
            reverse=True,
        )
        removed = []
        for entry in newest[keep:]:
            if entry == current:
                continue
            entry_lock = _try_lock_entry(entry)
            if entry_lock is None:
                continue
            try:
                if entry.is_dir():
                    shutil.rmtree(entry)
                    removed.append(entry)
            except FileNotFoundError:
                pass
            finally:
                entry_lock.close()
        return tuple(removed)
