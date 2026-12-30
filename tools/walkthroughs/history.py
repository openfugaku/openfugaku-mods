"""Bounded performance history beside each run's output.

One JSON line per executed guide lives at ``history.jsonl`` beside the run's
output directory: ``out/walkthroughs/<target>/history.jsonl`` for the default
mode directories. A lean run removes its passing reports, so the history is
the record of those guide timings. Parallel workers append under one file
lock, and rotation keeps the newest lines in place.
"""
import fcntl
import json
import os
from datetime import datetime, timezone
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[2]
LIMIT = 5000

_commit = None


def history_path(output):
    return Path(output).parent/'history.jsonl'


def git_commit():
    """The checkout's current commit, or None outside a readable repository."""
    global _commit
    if _commit is None:
        result = subprocess.run(['git', 'rev-parse', 'HEAD'], cwd=ROOT,
                                capture_output=True, text=True)
        _commit = result.stdout.strip() if result.returncode == 0 else ''
    return _commit or None


def entry(guide, mode, passed, performance, *, commit=None, now=None):
    from .evidence import performance_summary
    return dict(
        time=(now or datetime.now(timezone.utc)).isoformat(),
        guide=guide, mode=mode, passed=bool(passed),
        performance=performance_summary(performance),
        commit=git_commit() if commit is None else commit)


def append(path, record, *, limit=LIMIT):
    """Append one line and keep the newest `limit` lines under a file lock."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    line = json.dumps(record, separators=(',', ':')).encode()+b'\n'
    lock_path = path.with_name(path.name + '.lock')
    with lock_path.open('ab') as lock:
        fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        try:
            lines = path.read_bytes().splitlines() if path.is_file() else []
            lines = [row for row in lines if row.strip()]
            lines.append(line.rstrip(b'\n'))
            lines = lines[-limit:]
            temporary = path.with_name(path.name + '.tmp')
            temporary.write_bytes(b'\n'.join(lines)+b'\n')
            os.replace(temporary, path)
        finally:
            fcntl.flock(lock.fileno(), fcntl.LOCK_UN)
    return path


def record(output, guide, mode, passed, performance):
    """Append a finished guide's timing beside its run output."""
    return append(history_path(output), entry(guide, mode, passed, performance))
