"""Keep git from starting its own background maintenance in this clone.

    .venv/bin/python -m tools.workspace.git_maintenance

After a commit or fetch git starts ``git maintenance run --auto --detach``. Its
lock does not cover the detached part: up to and including git 2.54.0 the
process that took ``objects/maintenance.lock`` exits to go to the background
and deletes the lock on its way out, so every commit and fetch can start one
more repack of the whole object store (fixed upstream after 2.54.0 by the merge of
``ps/maintenance-daemonize-lockfix``). Every checkout, slot and session home
shares that store, so many sessions together ran a Mac out of memory.

Everything that sets a checkout up, or commits in one, calls this.
``mise run git-clean`` packs the store instead, one run at a time
(``tools/disk_usage/git_objects.py``).
"""
import os
from pathlib import Path
import subprocess
import sys
import time

OPTION = 'maintenance.auto'
# Git gives up at once when another command holds the config file's lock.
LOCK_TRIES = 20
LOCK_WAIT = 0.1


def is_off(path):
    result = subprocess.run(['git', 'config', '--local', '--type=bool', '--get', OPTION], cwd=path,
                            capture_output=True, text=True)
    return result.returncode == 0 and result.stdout.strip() == 'false'


def turn_off(path):
    """Set the option for the repository of the checkout at ``path``; whether that changed it.

    Writes only when needed: the config file is shared by every checkout.
    """
    for attempt in range(LOCK_TRIES):
        if is_off(path):
            return attempt > 0
        # --replace-all: a second, conflicting value would win over the first.
        result = subprocess.run(['git', 'config', '--local', '--replace-all', OPTION, 'false'],
                                cwd=path, capture_output=True, text=True,
                                env=dict(os.environ, LC_ALL='C'))
        if result.returncode == 0:
            return True
        if 'could not lock' not in result.stderr:
            break
        time.sleep(LOCK_WAIT)
    raise RuntimeError(f'Cannot set {OPTION}=false in {path}: {result.stderr.strip()}')


def submodules(path):
    """Every initialized submodule below ``path``, nested ones too."""
    listed = subprocess.run(['git', 'submodule', 'foreach', '--quiet', '--recursive',
                             'printf "%s\\0" "$displaypath"'], cwd=path, check=True,
                            capture_output=True, text=True).stdout
    return [Path(path) / name for name in listed.split('\0') if name]


def turn_off_everywhere(path):
    """Set the option for the checkout's repository and each submodule's.

    A submodule has its own repository, one per checkout, and reads none of its
    parent's configuration.
    """
    turn_off(path)
    for submodule in submodules(path):
        turn_off(submodule)


def turn_off_shared(path):
    """The quick form for a checkout already set up: its repository and Fujimod's."""
    turn_off(path)
    public = Path(path) / 'fujimod'
    if (public / '.git').exists():
        turn_off(public)


if __name__ == '__main__':
    turn_off_everywhere(Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2])
