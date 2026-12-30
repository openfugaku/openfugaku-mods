"""Timestamped full-build reports (outside Git)."""
import hashlib
import io
import json
import os
import sys
import tempfile
import time
from contextlib import contextmanager
from datetime import datetime, timezone
from pathlib import Path


def temporary_root():
    return Path(os.environ.get("TMPDIR", tempfile.gettempdir()))


def result_path(repository, unit, target=None):
    if target is None:
        from decomp.tools import build
        target = build.TARGET
    selected = target
    identity = hashlib.sha256(json.dumps([str(Path(repository).resolve()), selected.identity(unit)], sort_keys=True).encode()).hexdigest()[:20]
    return temporary_root() / "x70-buildresults" / identity / f"{unit}.json"


def read_result(repository, unit, target=None):
    """Missing or corrupt records never trigger a build in --no-build mode."""
    if target is None:
        from decomp.tools import build
        target = build.TARGET
    selected = target
    try:
        record = json.loads(result_path(repository, unit, selected).read_text())
        if (record["schema"] == 2 and record["repository"] == str(Path(repository).resolve())
                and record["target"] == selected.identity(unit)
                and record["unit"] == unit and isinstance(record["output"], str)
                and isinstance(record["timestamp"], (int, float))
                and isinstance(record["completed"], str)
                and isinstance(record["returncode"], int)):
            return record
    except (OSError, ValueError, KeyError, TypeError):
        pass
    return None


class Tee:
    def __init__(self, stream, capture):
        self.stream, self.capture = stream, capture

    def write(self, text):
        self.capture.write(text)
        return self.stream.write(text)

    def __getattr__(self, name):
        return getattr(self.stream, name)


@contextmanager
def record_result(repository, unit, configuration, hidden_lines):
    """Publish complete reports atomically, including builds that fail early."""
    started = time.time()
    out, err = io.StringIO(), io.StringIO()
    stdout, stderr = sys.stdout, sys.stderr
    sys.stdout, sys.stderr = Tee(stdout, out), Tee(stderr, err)
    status = {"returncode": 1}
    try:
        yield status
    except BaseException as failure:
        if isinstance(failure, SystemExit):
            status["returncode"] = failure.code if isinstance(failure.code, int) else 1
            if isinstance(failure.code, str):
                err.write(failure.code + "\n")
        else:
            err.write(f"{type(failure).__name__}: {failure}\n")
        raise
    finally:
        sys.stdout, sys.stderr = stdout, stderr
        timestamp = time.time()
        output = out.getvalue() + "".join(line + "\n" for line in hidden_lines) + err.getvalue()
        summary = next((line for line in output.splitlines() if " functions match " in line), None)
        from decomp.tools import build
        record = dict(schema=2, repository=str(Path(repository).resolve()), unit=unit, target=build.TARGET.identity(unit),
                      timestamp=timestamp, completed=datetime.fromtimestamp(timestamp, timezone.utc).isoformat(),
                      started=started, returncode=status["returncode"], summary=summary,
                      configuration=configuration, output=output)
        path = result_path(repository, unit)
        temporary = None
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(dir=path.parent, prefix=".result-", mode="w", delete=False) as file:
                temporary = Path(file.name)
                json.dump(record, file)
            os.replace(temporary, path)
        except OSError:
            pass  # Reporting must not change a build's result.
        finally:
            if temporary:
                temporary.unlink(missing_ok=True)


def nonmatching_allowance(size):
    """Most instructions a committed NONMATCHING function of size bytes may
    differ by: 10, or 2% of its instructions for functions over 2 KB."""
    return max(10, size // 4 // 50)
