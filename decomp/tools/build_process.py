"""Tie an external build command to the lifetime of its Python caller."""

from contextlib import contextmanager
import os
from pathlib import Path
import signal
import subprocess
import sys
import threading


@contextmanager
def popen(command, *, pass_fds=(), **kwargs):
    """Run in a dedicated process group and cancel it if the caller goes away."""
    if sys.platform == 'win32':
        with subprocess.Popen(command, **kwargs) as process:
            yield process
        return
    owner, lifetime = os.pipe()
    try:
        launcher = [sys.executable, str(Path(__file__).resolve()), str(owner),
                    ','.join(map(str, pass_fds)), *command]
        with subprocess.Popen(launcher, start_new_session=True,
                              pass_fds=(owner, *pass_fds), **kwargs) as process:
            os.close(owner)
            owner = None
            try:
                yield process
            finally:
                # Close before Popen waits, including when the caller unwinds.
                os.close(lifetime)
                lifetime = None
    finally:
        for fd in (owner, lifetime):
            if fd is not None:
                os.close(fd)


def run(command, **kwargs):
    with popen(command, **kwargs) as process:
        stdout, stderr = process.communicate()
    return subprocess.CompletedProcess(command, process.returncode, stdout, stderr)


def _launch(owner, pass_fds, command):
    # Ninja forwards TERM to the separate process groups it created for edges.
    # Keep this launcher alive to wait for Ninja and to bound group cleanup.
    signal.signal(signal.SIGTERM, lambda *_: None)
    with subprocess.Popen(command, pass_fds=pass_fds) as process:
        finished = threading.Event()

        def watch_owner():
            if os.read(owner, 1) == b'' and not finished.is_set():
                os.killpg(os.getpgrp(), signal.SIGTERM)
                if not finished.wait(2):
                    os.killpg(os.getpgrp(), signal.SIGKILL)

        threading.Thread(target=watch_owner, daemon=True).start()
        status = process.wait()
        finished.set()
    if status < 0:
        signum = -status
        if signum not in (signal.SIGKILL, signal.SIGSTOP):
            signal.signal(signum, signal.SIG_DFL)
        os.kill(os.getpid(), signum)
        return 128 + signum
    return status


if __name__ == '__main__':
    owner, descriptors, *command = sys.argv[1:]
    raise SystemExit(_launch(int(owner), tuple(map(int, descriptors.split(','))) if descriptors else (), command))
