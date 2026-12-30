"""Checked inputs that stay fixed for the lifetime of one process.

A build, emulator or walkthrough process reads its checked inputs from one
checkout and one build. Registry lookups, catalog projection and run documents
are repeated during setup and between waits, but those files cannot change
while the process runs. Remember each file's identity the first time it is
needed, then serve its bytes from memory.

`reload_bytes` is for files a caller may rewrite in the same process (mapped
manifests during unpacking, or test fixtures); it stats the file and reparses
only when its identity changed.
"""
from __future__ import annotations

import hashlib
import os
from pathlib import Path
import time

_DIGESTS: dict[str, tuple[tuple[int, ...], str]] = {}
_PREPARED: dict[str, tuple[tuple[int, ...], bytes]] = {}
# A file timestamp advances in clock ticks (milliseconds on Linux), so a file
# rewritten in place at the same size within one tick keeps its identity. As
# Git does for racy index entries, a version read this soon after it was
# written is not remembered: the next call reads it again.
RACY_NS = 1_000_000_000


def _identity(status):
    return (status.st_dev, status.st_ino, status.st_size,
            status.st_mtime_ns, status.st_ctime_ns)


def _settled(status):
    """Whether a later write must change this file's identity."""
    return max(status.st_mtime_ns, status.st_ctime_ns) < time.time_ns() - RACY_NS


def read_bytes(path):
    """Read path once per process, keyed by its identity at first use."""
    key = os.fspath(path)
    record = _PREPARED.get(key)
    if record is None:
        status = os.stat(key)
        record = (_identity(status), Path(key).read_bytes())
        _PREPARED[key] = record
    return record[1]


def reload_bytes(path):
    """Read path unless its current identity matches the prepared copy."""
    key = os.fspath(path)
    status = os.stat(key)
    current = _identity(status)
    record = _PREPARED.get(key)
    if record is None or record[0] != current:
        record = (current, Path(key).read_bytes())
        if _settled(status):
            _PREPARED[key] = record
        else:
            _PREPARED.pop(key, None)
    return record[1]


def reload_sha256(path):
    """Stream each file version once, retaining only its digest for repeated verification."""
    key = os.fspath(path)
    with open(key, 'rb') as stream:
        current = _identity(os.fstat(stream.fileno()))
        record = _DIGESTS.get(key)
        if record is not None and record[0] == current:
            return record[1]
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
        status = os.fstat(stream.fileno())
        if _identity(status) == current and _settled(status):
            _DIGESTS[key] = (current, digest)
        return digest
