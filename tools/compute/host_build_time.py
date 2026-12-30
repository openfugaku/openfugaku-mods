"""The CPU time of shared host builds is no test's own time.

`HostBuilder` keeps one Ninja workspace for every test. The first test that
needs a target pays for loading the whole graph and for every stale object,
whatever that test does itself, and the next one finds the work done. In PR
CI run 52046342463 a scroll replay limited to one second of its own passed 300
CPU seconds this way.

`HostBuilder` runs Ninja inside `shared_host_build`. A runner with a CPU limit
installs a `Recorder` for the running test, which adds up that time. Only the
main thread's time and the processes that ended during the build count as the
build's. Everything else a test runs, compiles or starts stays its own.
"""
from contextlib import contextmanager
import os
try:
    import resource
except ImportError:
    resource = None
import threading
import time

_recorder = None


class Recorder:
    """One test's shared host builds: `seconds` is their CPU time so far.

    `started()` is called before a build and `finished(seconds)` after it."""

    def __init__(self, started=lambda: None, finished=lambda seconds: None):
        self.started = started
        self.finished = finished
        self.seconds = 0.0


@contextmanager
def recording(recorder):
    """Give the shared host builds of this process to `recorder`."""
    global _recorder
    previous, _recorder = _recorder, recorder
    try:
        yield recorder
    finally:
        _recorder = previous


def _ended_children_seconds():
    if resource is None:
        times = os.times()
        return times.children_user + times.children_system
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return usage.ru_utime + usage.ru_stime


def _children():
    import psutil

    return {process.pid for process in psutil.Process().children()}


@contextmanager
def shared_host_build():
    recorder = _recorder
    if recorder is None or threading.current_thread() is not threading.main_thread():
        yield
        return
    earlier = _children()
    recorder.started()
    own, ended = time.thread_time(), _ended_children_seconds()
    try:
        yield
    finally:
        seconds = time.thread_time() - own
        # Starting a process also collects any finished child nobody waited
        # for. The system adds its time to the same total as Ninja's, so the
        # two cannot be told apart: the test keeps both.
        if earlier <= _children():
            seconds += _ended_children_seconds() - ended
        recorder.seconds += seconds
        recorder.finished(seconds)
