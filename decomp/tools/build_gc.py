"""Build-directory locks and a bounded, off-path two-hour collector."""
try:
    import fcntl
except ImportError:
    from tools import queue_lock as fcntl
import os
import shutil
import subprocess
import sys
import time
import uuid
from pathlib import Path


if not __package__:
    pass
from decomp.tools.build_timing import timed
from tools.compute.waiting import outside_test_timeout


@timed
def directory_lock(directory, message=None, name=".lock"):
    """Lock the current directory inode, retrying if a collector renamed it.

    A waiter may have opened the old lock before GC acquired it. Checking
    the inode after flock prevents that waiter from writing a replacement
    directory while holding the retired directory's lock.
    """
    directory = Path(directory)
    while True:
        directory.mkdir(parents=True, exist_ok=True)
        try:
            lock = open(directory / name, "a")
        except FileNotFoundError:
            continue
        try:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                if os.environ.get("FUJIMOD_BUILD_PROGRESS_LOG"):
                    from decomp.tools.build_progress import phase
                    phase(message or f"Waiting for build workspace: {directory}")
                if message:
                    sys.stderr.write(message + "\n")
                with outside_test_timeout():
                    fcntl.flock(lock, fcntl.LOCK_EX)
            current, held = os.stat(directory / name), os.fstat(lock.fileno())
            if (current.st_dev, current.st_ino) != (held.st_dev, held.st_ino):
                lock.close()
                continue
            try:
                os.utime(lock.fileno(), None)
            except (TypeError, OSError):
                os.utime(directory / name, None)
            os.set_inheritable(lock.fileno(), True)
            return lock
        except FileNotFoundError:
            lock.close()
        except BaseException:
            lock.close()
            raise


def schedule(root, *, repo_root=None):
    """Start at most one collector per ten minutes, without waiting for it.

    FUJIMOD_BUILD_GC=off keeps the detached collector from competing for CI
    disk I/O. Jobs that carry a build root forward prune it before saving.
    """
    if os.environ.get("FUJIMOD_BUILD_GC") == "off":
        return
    root = Path(root)
    root.mkdir(parents=True, exist_ok=True)
    with open(root / ".gc-lock", "a") as guard:
        try:
            fcntl.flock(guard, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return
        stamp = root / ".gc"
        try:
            if time.time() - stamp.stat().st_mtime < 600:
                return
        except FileNotFoundError:
            pass
        stamp.touch()
        kwargs = dict(stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if sys.platform != "win32":
            kwargs.update(start_new_session=True, pass_fds=(guard.fileno(),))
        command = [sys.executable, str(Path(__file__).resolve()), "--run", str(root)]
        if repo_root is not None:
            command += ["--repo", str(Path(repo_root).resolve())]
        subprocess.Popen(command, **kwargs)


def activity(directory):
    # Older graphs did not touch .lock. Their last state/runtime is also
    # evidence of use; once they expire, new graphs only need the lock stat.
    stamps = []
    for name in (".lock", ".metadata-lock", "state.json", "runtime.json", "manifest.json"):
        try:
            stamps.append(os.stat(os.path.join(directory, name)).st_mtime)
        except FileNotFoundError:
            pass
    return max(stamps, default=os.stat(directory).st_mtime)


def collect(root, hours=2, now=None, *, repo_root=None):
    """Rename expired, unlocked roots before deleting their contents."""
    root = Path(root)
    cutoff = (time.time() if now is None else now) - hours * 3600
    retired = []
    parents = [root, root / "areas", root / "indexes"]
    for parent in parents:
        try:
            entries = list(os.scandir(parent))
        except FileNotFoundError:
            continue
        for entry in entries:
            if entry.name.startswith(".") or not entry.is_dir(follow_symlinks=False):
                continue
            if parent == root and not entry.name.startswith(("app-", "kernel0-", "kernel1-")):
                continue
            try:
                last_use = activity(entry.path)
                if last_use >= cutoff:
                    continue
                from contextlib import ExitStack
                with ExitStack() as stack:
                    locks = []
                    for name in ((".lock", ".metadata-lock") if parent.name == "indexes" else (".lock",)):
                        path = os.path.join(entry.path, name)
                        try:
                            lock = open(path, "x+")
                            os.utime(lock.fileno(), (last_use, last_use))
                        except FileExistsError:
                            lock = open(path, "a")
                        locks.append(stack.enter_context(lock))
                    try:
                        for lock in locks:
                            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    except BlockingIOError:
                        continue
                    if activity(entry.path) >= cutoff:
                        continue
                    destination = parent / (".gc-" + entry.name + "-" + uuid.uuid4().hex)
                    os.rename(entry.path, destination)
                    retired.append(destination)
            except (FileNotFoundError, NotADirectoryError):
                continue
    # A crashed collector can leave renamed roots. They are unreachable by
    # builders, so retry their deletion on the next run.
    for parent in parents:
        if parent.exists():
            retired.extend(path for path in parent.glob(".gc-*") if path.is_dir())
    for directory in set(retired):
        shutil.rmtree(directory, ignore_errors=True)
    if repo_root is not None:
        repository = Path(repo_root).resolve()
        from tools.disk_usage.clean import prune_bound_outputs

        prune_bound_outputs(repository)
    return len(set(retired))


if __name__ == "__main__":
    if len(sys.argv) not in (3, 5) or sys.argv[1] != "--run" or (len(sys.argv) == 5 and sys.argv[3] != "--repo"):
        raise SystemExit("build_gc.py --run BUILD_ROOT [--repo REPOSITORY]")
    collect(sys.argv[2], repo_root=Path(sys.argv[4]) if len(sys.argv) == 5 else None)
