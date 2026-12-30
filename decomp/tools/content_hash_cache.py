"""Persistent SHA-256 cache for source files with stable filesystem identity."""
from concurrent.futures import ThreadPoolExecutor
import fcntl
import hashlib
import os
from pathlib import Path
import sqlite3
import stat
import threading
from time import time_ns


_DATABASE = None
_DATABASE_IDENTITY = None
_DATABASE_LOCK = threading.RLock()
_MAX_PATHS_IN_QUERY = 512


def _cache_path():
    from decomp.tools import build
    workspace = hashlib.sha256(str(build.ROOT.resolve()).encode()).hexdigest()[:16]
    return build.build_root() / "content-hashes" / workspace / "files-v2.sqlite"


def _stat_key(path, file_stat):
    return (os.path.abspath(os.fspath(path)), file_stat.st_size,
            file_stat.st_mtime_ns, file_stat.st_ctime_ns, file_stat.st_ino,
            file_stat.st_nlink)


def _hash_file(path):
    with open(path, "rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def _content_hash_columns(database):
    return {row[1] for row in database.execute("PRAGMA table_info(content_hash)")}


def _initialize_database(database, path):
    """Create or migrate the table only when the read-only schema check needs it."""
    columns = _content_hash_columns(database)
    if columns and {"ctime_ns", "nlink"} <= columns:
        return

    lock_path = Path(str(path) + ".schema.lock")
    with lock_path.open("a+b") as lock_file:
        fcntl.flock(lock_file.fileno(), fcntl.LOCK_EX)
        try:
            columns = _content_hash_columns(database)
            if not columns:
                database.execute("PRAGMA journal_mode = WAL")
                database.execute(
                    "CREATE TABLE IF NOT EXISTS content_hash ("
                    "path TEXT NOT NULL, size INTEGER NOT NULL, mtime_ns INTEGER NOT NULL, "
                    "ctime_ns INTEGER NOT NULL DEFAULT 0, "
                    "inode INTEGER NOT NULL, nlink INTEGER NOT NULL DEFAULT -1, "
                    "digest TEXT NOT NULL, "
                    "PRIMARY KEY (path, size, mtime_ns, inode))")
                columns = _content_hash_columns(database)
            if "ctime_ns" not in columns:
                # Legacy rows safely miss until their next batch replaces them.
                database.execute(
                    "ALTER TABLE content_hash ADD COLUMN ctime_ns INTEGER NOT NULL DEFAULT 0")
            if "nlink" not in columns:
                # An unknown link count cannot distinguish a hard-link event from an edit.
                database.execute(
                    "ALTER TABLE content_hash ADD COLUMN nlink INTEGER NOT NULL DEFAULT -1")
        finally:
            fcntl.flock(lock_file.fileno(), fcntl.LOCK_UN)


def _database():
    global _DATABASE, _DATABASE_IDENTITY
    path = _cache_path()
    identity = (os.getpid(), str(path))
    with _DATABASE_LOCK:
        if identity == _DATABASE_IDENTITY:
            return _DATABASE
        if (_DATABASE is not None and _DATABASE_IDENTITY
                and _DATABASE_IDENTITY[0] == identity[0]):
            _DATABASE.close()
        path.parent.mkdir(parents=True, exist_ok=True)
        database = sqlite3.connect(path, timeout=0.1, check_same_thread=False)
        try:
            _initialize_database(database, path)
        except BaseException:
            database.close()
            raise
        _DATABASE = database
        _DATABASE_IDENTITY = identity
        return database


def _discard_database(database):
    global _DATABASE, _DATABASE_IDENTITY
    with _DATABASE_LOCK:
        if database is _DATABASE:
            database.close()
            _DATABASE = None
            _DATABASE_IDENTITY = None


def file_content_digests(paths):
    """Return SHA-256 digests, hashing only paths with a new stat identity.

    Changed inode, size, nanosecond mtime or ctime is rehashed, including
    changes that also alter the hard-link count. Each refreshed identity
    replaces older entries for that path.
    """
    inputs = []
    for item in paths:
        if isinstance(item, tuple):
            name, path, file_stat = item
        else:
            name, path = os.fspath(item), Path(item)
            try:
                file_stat = path.stat()
            except OSError:
                continue
        if not stat.S_ISREG(file_stat.st_mode):
            continue
        inputs.append((os.fspath(name), Path(path), file_stat))
    if not inputs:
        return {}

    digests = {}
    changed = []
    database = None
    try:
        with _DATABASE_LOCK:
            database = _database()
            indexed = [(name, path, _stat_key(path, file_stat))
                       for name, path, file_stat in inputs]
            cached = {}
            cached_by_content_identity = {}
            paths = [item[2][0] for item in indexed]
            variable_limit = max(
                1, database.getlimit(sqlite3.SQLITE_LIMIT_VARIABLE_NUMBER))
            query_chunk_size = min(variable_limit, _MAX_PATHS_IN_QUERY)
            common_directory = None
            if len(paths) > query_chunk_size and os.name == "posix":
                try:
                    common_directory = os.path.commonpath(
                        os.path.dirname(path) for path in paths)
                except ValueError:
                    common_directory = None
            if common_directory not in (None, os.sep):
                directory = common_directory.rstrip(os.sep)
                lower = directory + os.sep if directory else os.sep
                upper = directory + "0" if directory else "0"
                rows = database.execute(
                    "SELECT path, size, mtime_ns, ctime_ns, inode, nlink, digest FROM content_hash "
                    "WHERE path >= ? AND path < ?", (lower, upper))
                rows = list(rows)
                cached.update({(path, size, mtime_ns, ctime_ns, inode, nlink): digest
                               for path, size, mtime_ns, ctime_ns, inode, nlink, digest in rows})
                cached_by_content_identity.update({(path, size, mtime_ns, inode):
                                                   (ctime_ns, nlink, digest)
                                                   for path, size, mtime_ns, ctime_ns, inode, nlink, digest in rows})
            else:
                for offset in range(0, len(paths), query_chunk_size):
                    chunk = paths[offset:offset + query_chunk_size]
                    placeholders = ",".join("?" for _ in chunk)
                    rows = database.execute(
                        "SELECT path, size, mtime_ns, ctime_ns, inode, nlink, digest FROM content_hash "
                        f"WHERE path IN ({placeholders})", chunk)
                    rows = list(rows)
                    cached.update({(path, size, mtime_ns, ctime_ns, inode, nlink): digest
                                   for path, size, mtime_ns, ctime_ns, inode, nlink, digest in rows})
                    cached_by_content_identity.update({(path, size, mtime_ns, inode):
                                                       (ctime_ns, nlink, digest)
                                                       for path, size, mtime_ns, ctime_ns, inode, nlink, digest in rows})
            # A filesystem can give two writes the same change time, so a row
            # recorded in the current second is not trusted: the next call
            # reads the file again, as input_metadata.digest does.
            settled_before = time_ns() // 1_000_000_000 * 1_000_000_000
            for name, path, key in indexed:
                digest = cached.get(key)
                if digest is None:
                    content_identity = (key[0], key[1], key[2], key[4])
                    previous = cached_by_content_identity.get(content_identity)
                    if previous is not None:
                        cached_ctime, cached_nlink, previous_digest = previous
                        if (cached_ctime == key[3] and cached_nlink < 0
                                and cached_ctime < settled_before):
                            # A migrated row has no link-count evidence, but exact ctime is safe.
                            digests[name] = previous_digest
                            changed.append((name, path, key, previous_digest))
                            continue
                    changed.append((name, path, key, None))
                elif key[3] < settled_before:
                    digests[name] = digest
                else:
                    changed.append((name, path, key, None))

            def refresh(item):
                name, path, key, reusable_digest = item
                try:
                    digest = reusable_digest or _hash_file(path)
                except FileNotFoundError:
                    return None
                try:
                    current = path.stat()
                except OSError:
                    return None
                current_key = _stat_key(path, current)
                while current_key != key:
                    key = current_key
                    try:
                        digest = _hash_file(path)
                    except FileNotFoundError:
                        return None
                    try:
                        current = path.stat()
                    except OSError:
                        return None
                    current_key = _stat_key(path, current)
                return name, digest, (*key, digest)

            updates = []
            with ThreadPoolExecutor(max_workers=min(16, len(changed) or 1)) as executor:
                for result in executor.map(refresh, changed):
                    if result is not None:
                        name, digest, row = result
                        digests[name] = digest
                        updates.append(row)

            if updates:
                try:
                    database.execute("PRAGMA synchronous = NORMAL")
                    with database:
                        database.executemany(
                            "DELETE FROM content_hash WHERE path = ?", ((row[0],) for row in updates))
                        database.executemany(
                            "INSERT OR REPLACE INTO content_hash "
                            "(path, size, mtime_ns, ctime_ns, inode, nlink, digest) "
                            "VALUES (?, ?, ?, ?, ?, ?, ?)", updates)
                except sqlite3.Error:
                    _discard_database(database)
    except sqlite3.Error:
        if database is not None:
            _discard_database(database)
        return {name: _hash_file(path) for name, path, _ in inputs}
    return digests
