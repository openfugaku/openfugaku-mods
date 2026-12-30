"""Optional elapsed-time diagnostics for the real build phases."""
from functools import wraps
import os
from pathlib import Path
import sys
import time

ENABLED = 'FUJIMOD_BUILD_TIMINGS'
DESTINATION = 'FUJIMOD_BUILD_TIMINGS_FILE'
PREFIX = 'build timing: '


def _emit(line):
    if destination := os.environ.get(DESTINATION):
        try:
            with Path(destination).open('a') as stream:
                stream.write(line + '\n')
            return
        except OSError:
            pass
    print(line, file=sys.stderr, flush=True)


def timed(function):
    @wraps(function)
    def measured(*args, **kwargs):
        if os.environ.get(ENABLED) != '1':
            return function(*args, **kwargs)
        started = time.perf_counter()
        try:
            return function(*args, **kwargs)
        finally:
            _emit(f'{PREFIX}{function.__module__}.{function.__name__} '
                  f'{time.perf_counter() - started:.3f}s')
    return measured
