"""The machine's CPU slots, shared by every build, test and walkthrough worker.

See DESIGN.md, "CPU budget". A slot is an ``flock`` on one lock file; the
kernel releases it when the holder exits, however it exits.
"""
from collections import Counter
from contextlib import contextmanager
try:
    import fcntl
except ImportError:
    from tools import queue_lock as fcntl
import math
import os
from pathlib import Path
import sys
import tempfile
try:
    import termios
except ImportError:
    termios = None
import threading
import time

from tools.compute.waiting import outside_test_timeout

HELD = 'FUJIMOD_CPU_SLOTS'
JOBSERVER = '--jobserver-auth=fifo:'
OVERRIDE = 'FUJIMOD_CPUS'
POLL_SECONDS = 0.1
IDLE_SECONDS = 5.0
REGROW_SECONDS = 1.0


def cgroup_cpus(path=Path('/sys/fs/cgroup/cpu.max')):
    """The cgroup v2 quota in whole CPUs, or None when unlimited or absent."""
    try:
        quota, period = path.read_text().split()
    except (OSError, ValueError):
        return None
    if quota == 'max':
        return None
    return max(1, math.ceil(int(quota) / int(period)))


def override():
    """The CPUs ``FUJIMOD_CPUS`` lets this process take, or None when it is not set."""
    value = os.environ.get(OVERRIDE)
    if not value:
        return None
    count = int(value)
    if count < 1:
        raise ValueError(f'{OVERRIDE} must be at least 1')
    return count


def available():
    """The CPUs this process may use."""
    return override() or detected()


def machine():
    """The CPUs all takers share: a lower ``FUJIMOD_CPUS`` limits its own process, not the machine.

    Counting it as the machine's would confine that process to the first few
    lock files, which every other taker uses too, so it could wait for good
    beside free slots.
    """
    return max(detected(), override() or 0)


def detected():
    """The CPUs the machine, its affinity set and its cgroup quota give this process."""
    if hasattr(os, 'sched_getaffinity'):
        count = len(os.sched_getaffinity(0))
        quota = cgroup_cpus()
        return min(count, quota) if quota else count
    return os.cpu_count() or 1


def directory():
    base = os.environ.get('XDG_RUNTIME_DIR') if sys.platform.startswith('linux') else None
    uid = os.getuid() if hasattr(os, 'getuid') else os.environ.get('USERNAME', 'user')
    path = Path(base or tempfile.gettempdir()) / f'fujimod-cpu-{uid}'
    path.mkdir(mode=0o700, exist_ok=True)
    return path


def _busy(folder, count):
    """Holder labels, as '6 walkthrough workers, 4 build jobs'."""
    labels = Counter()
    for index in range(count):
        try:
            text = (folder / f'{index}.lock').read_text().strip()
        except OSError:
            continue
        if text:
            labels[text.split('\t', 1)[0]] += 1
    return ', '.join(f'{n} {label}' for label, n in labels.most_common()) or 'none labeled'


def _take(folder, indices, want, label):
    taken = []
    for index in indices:
        if len(taken) == want:
            break
        fd = os.open(folder / f'{index}.lock', os.O_RDWR | os.O_CREAT | os.O_CLOEXEC, 0o600)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            os.close(fd)
            continue
        os.ftruncate(fd, 0)
        os.pwrite(fd, f'{label}\t{os.getpid()}\n'.encode(), 0)
        taken.append(fd)
    return taken


def _release(taken):
    for fd in taken:
        os.ftruncate(fd, 0)
        os.close(fd)


@contextmanager
def slots(want, *, label, share=1, stream=None):
    """Hold between one and ``want`` CPU slots; yields how many are held.

    A process whose ancestor holds slots reuses them without waiting. Waiting
    prints one line first and one when work starts; results never depend on it.
    ``label`` names one unit in the busy summary, plural ("build jobs").
    ``share`` caps what every holder of this kind may take together: takers
    with a share use the lowest slots only, and full-share takers start from
    the highest, so a capped kind never fills the machine.
    """
    if want < 1:
        raise ValueError('a CPU request needs at least one slot')
    if sys.platform == 'win32':
        yield min(want, available())
        return
    if held := os.environ.get(HELD):
        yield min(want, int(held))
        return
    stream = sys.stderr if stream is None else stream
    if sys.platform == 'win32':
        yield ''
        return
    folder, count = directory(), machine()
    want = min(want, available())
    allowed = max(1, int(count * share))
    indices = range(allowed) if allowed < count else range(count - 1, -1, -1)
    scope = (f'{allowed} slots for {label} ({share:g} of {count} CPUs)' if allowed < count
             else f'{count} CPU slots')
    waited, taken = None, _take(folder, indices, want, label)
    if not taken:
        waited = time.monotonic()
        print(f'cpu: waiting for 1 of {scope} (busy: {_busy(folder, count)}). '
              'Waiting does not change results.', file=stream, flush=True)
        with outside_test_timeout():
            while not taken:
                time.sleep(POLL_SECONDS)
                taken = _take(folder, indices, want, label)
    if waited is not None:
        print(f'cpu: started after {time.monotonic() - waited:.0f} s.', file=stream, flush=True)
    previous = os.environ.get(HELD)
    os.environ[HELD] = str(len(taken))
    try:
        yield len(taken)
    finally:
        if previous is None:
            os.environ.pop(HELD, None)
        else:
            os.environ[HELD] = previous
        _release(taken)


def inherited_jobserver(environment=None):
    """Whether a parent's jobserver reaches this process through MAKEFLAGS."""
    return JOBSERVER in (os.environ if environment is None else environment).get('MAKEFLAGS', '')


@contextmanager
def jobserver(limit, *, label):
    """A GNU make FIFO jobserver whose tokens are CPU slots; yields its MAKEFLAGS.

    Run under one held slot, which is the client's implicit token. A thread
    turns free slots into tokens whenever the client has taken every token,
    up to ``limit`` jobs. Ninja takes a token only when a job ends, so a
    token counts as idle after ``IDLE_SECONDS`` unread; its slot goes back and
    the server waits ``REGROW_SECONDS`` before growing, so another taker can
    claim it. Concurrent builds trade CPUs as they start and finish.
    """
    if sys.platform == 'win32':
        yield ''
        return
    folder, count = directory(), machine()
    limit = min(limit, available())
    indices = range(count - 1, -1, -1)
    taken, stop = [], threading.Event()
    with tempfile.TemporaryDirectory(prefix='fujimod-jobserver-') as temporary:
        fifo = Path(temporary) / 'fifo'
        os.mkfifo(fifo, 0o600)
        # FIONREAD counts a FIFO's bytes only on a read-only descriptor (macOS).
        tokens = os.open(fifo, os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC)
        refill = os.open(fifo, os.O_WRONLY | os.O_NONBLOCK | os.O_CLOEXEC)

        def serve():
            idle_since, regrow = None, 0.0
            while not stop.wait(POLL_SECONDS):
                now = time.monotonic()
                unread = int.from_bytes(fcntl.ioctl(tokens, termios.FIONREAD, bytes(4)), sys.byteorder)
                if unread:
                    idle_since = idle_since or now
                    if now - idle_since >= IDLE_SECONDS:
                        try:
                            idle = len(os.read(tokens, min(unread, len(taken))))
                        except BlockingIOError:
                            idle = 0
                        _release([taken.pop() for _ in range(idle)])
                        idle_since, regrow = None, now + REGROW_SECONDS
                    continue
                idle_since = None
                want = limit - 1 - len(taken)
                if want > 0 and now >= regrow and (more := _take(folder, indices, want, label)):
                    taken.extend(more)
                    os.write(refill, b'+' * len(more))

        thread = threading.Thread(target=serve, name='cpu jobserver', daemon=True)
        thread.start()
        try:
            yield f'-j {JOBSERVER}{fifo}'
        finally:
            stop.set()
            thread.join()
            os.close(tokens)
            os.close(refill)
            _release(taken)
