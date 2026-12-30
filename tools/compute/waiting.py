"""Time a test spends waiting for a shared resource is not the test's own time.

A pytest worker that blocks on another worker's build directory lock or CPU
slots is idle; that wait says nothing about the test's speed. pytest-timeout's
signal method counts it anyway, so a test behind a long build on another worker
failed its limit without having run (PR CI run 49523093471: thirteen OTA client
tests failed at 300 s in ``build_gc.directory_lock``).

``outside_test_timeout`` holds the remaining time of an armed pytest-timeout
signal timer while the caller waits and restores it afterwards. The wait itself
is still bounded by ``WAIT_LIMIT_SECONDS``, so a deadlock still fails the test,
with its stack inside the wait. Outside a test, off the main thread, under the
thread method or with no timer armed, it changes nothing.
"""
from contextlib import contextmanager
import os
import signal
import threading

WAIT_LIMIT_SECONDS = 900.0


def _armed_timer():
    """The remaining (seconds, interval) of the test's signal timer, or None."""
    if not os.environ.get("PYTEST_CURRENT_TEST") or not hasattr(signal, "setitimer"):
        return None
    if threading.current_thread() is not threading.main_thread():
        return None
    remaining, interval = signal.getitimer(signal.ITIMER_REAL)
    return (remaining, interval) if remaining > 0 else None


@contextmanager
def outside_test_timeout(limit=WAIT_LIMIT_SECONDS):
    """Wait without spending the current test's pytest-timeout budget."""
    timer = _armed_timer()
    if timer is None:
        yield
        return
    remaining, interval = timer
    signal.setitimer(signal.ITIMER_REAL, remaining + limit, interval)
    try:
        yield
    finally:
        signal.setitimer(signal.ITIMER_REAL, remaining, interval)
