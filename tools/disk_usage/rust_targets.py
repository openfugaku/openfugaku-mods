"""Keep registered Cargo build targets within a shared workspace budget."""

from contextlib import contextmanager
try:
    import fcntl
except ImportError:
    import sys as _sys
    from pathlib import Path as _Path
    _sys.path.insert(0, str(_Path(__file__).resolve().parents[1]))
    from tools import queue_lock as fcntl
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time


GIB = 1024 ** 3
TOTAL_LIMIT = 16 * GIB
PRESSURE_LIMIT = 12 * GIB
# A cold release build of the usual local set, the Python extension and the
# fujimod-emulator binary, filled a fresh target with 4,832,884 KiB (4.61 GiB)
# on macOS arm64. Half again that size keeps one complete build in an active
# checkout, so the post-build sweep never forces a rebuild of what it holds.
PER_TARGET_LIMIT = 7 * GIB
PRESSURE_FREE = 30 * GIB
PROFILE_NAMES = frozenset({"debug", "release", "release-web", "debugger"})
SKIP_DIRS = frozenset({"build", "deps", "examples", "incremental", "native", ".fingerprint"})
SIZE = re.compile(r"([\d.]+)\s+(GiB|GB|MiB|MB|KiB|KB|B)\b")


class SweepUnavailable(RuntimeError):
    """The checkout's mise configuration does not activate cargo-sweep."""


def local_targets(root: Path):
    """Return the Cargo targets owned by this checkout."""
    root = Path(root).resolve()
    return [(project / "target", project) for project in (root / "fujimod", root / "native")
            if (project / "Cargo.toml").is_file() and (project / "target").is_dir()]


def allocated_bytes(path: Path) -> int:
    result = subprocess.run(["du", "-sk", str(path)], capture_output=True, text=True)
    return int(result.stdout.split()[0]) * 1024 if result.returncode == 0 and result.stdout else 0


def sweep_available(project: Path) -> bool:
    """Whether the checkout's mise configuration activates the cargo-sweep shim."""
    result = subprocess.run(["mise", "which", "cargo-sweep"], cwd=project,
                            capture_output=True, text=True)
    return result.returncode == 0


def total_limit(root: Path) -> int:
    return PRESSURE_LIMIT if shutil.disk_usage(root).free < PRESSURE_FREE else TOTAL_LIMIT


def common_git_dir(root: Path) -> Path | None:
    """Resolve a worktree's shared Git directory without spawning Git."""
    marker = Path(root) / ".git"
    if marker.is_dir():
        return marker.resolve()
    try:
        value = marker.read_text().strip()
    except OSError:
        return None
    if not value.startswith("gitdir:"):
        return None
    git_dir = Path(value.partition(":")[2].strip())
    if not git_dir.is_absolute():
        git_dir = marker.parent / git_dir
    git_dir = git_dir.resolve()
    try:
        common = (git_dir / "commondir").read_text().strip()
    except OSError:
        return git_dir
    path = Path(common)
    return (git_dir / path).resolve() if not path.is_absolute() else path.resolve()


def profile_directories(target: Path):
    """Find Cargo profile directories without walking dependency contents."""
    found = []
    pending = [Path(target)]
    while pending:
        directory = pending.pop()
        try:
            entries = list(os.scandir(directory))
        except OSError:
            continue
        names = {entry.name for entry in entries}
        if ".cargo-lock" in names or ("deps" in names and ".fingerprint" in names):
            found.append(directory)
            continue
        for entry in entries:
            if entry.name in SKIP_DIRS or entry.name.startswith("."):
                continue
            try:
                if entry.is_dir(follow_symlinks=False):
                    pending.append(Path(entry.path))
            except OSError:
                continue
    return sorted(set(found))


def newest_activity(target: Path) -> float:
    """Newest profile or fingerprint mtime under a Cargo target.

    Cargo rewrites fingerprint files on every build, so the newest one dates the
    checkout's last build even when the profile directories themselves are old.
    """
    newest = 0.0
    for directory in profile_directories(target):
        for base in (directory, directory / ".fingerprint"):
            try:
                newest = max(newest, base.stat().st_mtime)
            except OSError:
                continue
        try:
            with os.scandir(directory / ".fingerprint") as entries:
                crates = [entry for entry in entries if entry.is_dir(follow_symlinks=False)]
        except OSError:
            continue
        for crate in crates:
            try:
                newest = max(newest, crate.stat(follow_symlinks=False).st_mtime)
                with os.scandir(crate.path) as children:
                    stamps = [child.stat(follow_symlinks=False).st_mtime for child in children]
            except OSError:
                continue
            if stamps:
                newest = max(newest, *stamps)
    return newest


@contextmanager
def target_locks(target: Path, *, wait: bool):
    """Hold every existing profile lock while cargo-sweep updates the target.

    Cargo locks one target profile at a time. Locking the profile directories
    in one nonblocking pass avoids racing a build and avoids lock-order
    deadlocks when two profiles build alongside each other.
    """
    target = Path(target)
    while True:
        locks = []
        busy = False
        for directory in profile_directories(target):
            try:
                lock = (directory / ".cargo-lock").open("a")
            except OSError:
                continue
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                lock.close()
                busy = True
                break
            locks.append(lock)
        if not busy:
            try:
                yield locks
            finally:
                for lock in reversed(locks):
                    lock.close()
            return
        for lock in reversed(locks):
            lock.close()
        if not wait:
            yield None
            return
        time.sleep(0.5)


def sweep(project: Path, target: Path, max_bytes: int, *, dry_run: bool) -> int:
    """Use Cargo's fingerprint-aware oldest-first size sweep."""
    command = ["cargo", "sweep", "--maxsize", f"{max_bytes // (1024 * 1024)}MiB"]
    if dry_run:
        command.append("--dry-run")
    command.append(str(project))
    result = subprocess.run(
        command, cwd=project,
        env={**os.environ, "CARGO_TARGET_DIR": str(target)},
        capture_output=True, text=True,
    )
    if result.returncode:
        message = result.stderr.strip()
        if 'cargo-sweep' in message and ('No version is set for shim' in message
                                         or 'not currently active' in message):
            raise SweepUnavailable(message)
        raise RuntimeError(f"{' '.join(command)} failed: {message}")
    match = SIZE.search(result.stdout + result.stderr)
    if not match:
        target = Path(os.environ.get("CARGO_TARGET_DIR", project / "target"))
        return max(0, allocated_bytes(target) - max_bytes) if dry_run else 0
    units = {"GiB": GIB, "GB": 10**9, "MiB": GIB // 1024, "MB": 10**6,
             "KiB": 1024, "KB": 1000, "B": 1}
    return int(float(match[1]) * units[match[2]])


def target_plan(root: Path, *, targets=None, measure=allocated_bytes, recency=None,
                budget=None):
    """Plan target sweeps from one machine-wide budget, least recently used first.

    No target may keep more than PER_TARGET_LIMIT. When the capped total exceeds
    the budget, the surplus comes from the oldest target first, down to an empty
    target before a recent one loses artifacts. The budget meters the targets
    the caller may sweep; a leased checkout's target stays out of both. The
    return value holds the size above each share.
    """
    entries = local_targets(root) if targets is None else list(targets)
    entries = [(Path(target), Path(project)) for target, project in entries if Path(target).is_dir()]
    if not entries:
        return []
    recency = newest_activity if recency is None else recency
    budget = total_limit(root) if budget is None else budget
    records = []
    for target, project in entries:
        size = measure(target)
        records.append([target, project, size, PER_TARGET_LIMIT, recency(target)])
    surplus = sum(min(size, cap) for _, _, size, cap, _ in records) - budget
    if surplus > 0:
        for record in sorted(records, key=lambda record: (record[4], str(record[0]))):
            if surplus <= 0:
                break
            take = min(record[3], surplus)
            record[3] -= take
            surplus -= take
    return [(target, project, cap, size - cap)
            for target, project, size, cap, _ in records if size > cap]


def collect(root: Path, *, wait=True):
    """Prune oldest Cargo artifacts after taking every target's build locks."""
    root = Path(root).resolve()
    reclaimed = 0
    for target, project, cap, planned in target_plan(root):
        if not sweep_available(project):
            print(f"Skipping Cargo target {target}: cargo-sweep is not active in {project}",
                  file=sys.stderr)
            continue
        with target_locks(target, wait=wait) as locks:
            if not locks:
                continue
            # A build may have changed the size while this collector waited.
            if allocated_bytes(target) <= cap:
                continue
            try:
                reclaimed += sweep(project, target, cap, dry_run=False)
            except SweepUnavailable as error:
                print(f"Skipping Cargo target {target}: {error}", file=sys.stderr)
    return reclaimed


def schedule(root: Path):
    """Run at most one target collector per ten minutes, away from rustc."""
    root = Path(root).resolve()
    common = common_git_dir(root)
    if common is None:
        return
    guard_root = common / "x70-build-native"
    guard_root.mkdir(parents=True, exist_ok=True)
    with (guard_root / ".rust-gc-lock").open("a") as guard:
        try:
            fcntl.flock(guard, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return
        stamp = guard_root / ".rust-gc"
        try:
            if time.time() - stamp.stat().st_mtime < 600:
                return
        except FileNotFoundError:
            pass
        stamp.touch()
        subprocess.Popen(
            [sys.executable, "-m", "tools.disk_usage.rust_targets", "--run", str(root)],
            cwd=Path(__file__).resolve().parents[2],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            start_new_session=True,
        )


def main():
    if len(sys.argv) != 3 or sys.argv[1] != "--run":
        raise SystemExit("rust_targets.py --run REPOSITORY")
    root = Path(sys.argv[2])
    print(f"Cargo target cleanup: {collect(root)} bytes removed", flush=True)
    if sys.platform == "darwin":
        from tools.disk_usage import cargo_dedupe
        print(f"Cargo outputs shared with other checkouts: {cargo_dedupe.collect(root)} bytes",
              flush=True)


if __name__ == "__main__":
    main()
