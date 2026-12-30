"""Refuse a check in a sparse checkout that leaves out files the check reads.

    from tools.workspace import sparse
    sparse.require_whole('The mod layer check', ROOT, ('decomp', 'firmware', 'tools'))

A Claude session's home is a sparse checkout (``claude_worktree.py``); the
``tools`` package refuses to import what it leaves out. A check that walks
directories would instead pass or fail on the files that happen to be there,
so it first calls ``require_whole`` with the top-level directories it reads.
A checkout that leaves out other directories runs it: PR CI's jobs check out
everything but parts of ``lab``. That also refuses to run from another
checkout's code: started in a home that leaves out a namespace package such as
``decomp``, Python loads the main checkout's copy, which would check the main
checkout's files.
"""
from pathlib import Path
import subprocess

from tools import WHOLE, is_sparse


def checkout_of(directory):
    """(top level, common git directory) of the checkout holding ``directory``, or None."""
    result = subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--show-toplevel',
                             '--git-common-dir'], cwd=directory, capture_output=True, text=True)
    if result.returncode:
        return None
    top, common = result.stdout.splitlines()
    return Path(top).resolve(), Path(common).resolve()


def left_out(root, reads):
    """The directories of ``reads`` that the checkout at ``root`` leaves out, wholly or in part."""
    if not is_sparse(root):
        return []
    listed = subprocess.run(['git', 'ls-files', '-t', '-z', '--', *reads], cwd=root, check=True,
                            capture_output=True, text=True).stdout
    # -t marks a file the sparse patterns leave out with S.
    absent = {entry[2:].split('/', 1)[0] for entry in listed.split('\0') if entry.startswith('S ')}
    return [name for name in reads if name in absent]


def problem(purpose, root, reads, directory=None):
    """Why ``purpose``, which reads the directories ``reads`` of ``root``, cannot run; or None."""
    root = Path(root).resolve()
    started, own = checkout_of(directory or Path.cwd()), checkout_of(root)
    if started and own and started != own and started[1] == own[1] and is_sparse(started[0]):
        return (f'{purpose} was started in the sparse checkout {started[0]}, which leaves its code '
                f'out, so it loaded from {root}; check the whole tree out there with `{WHOLE}`')
    if absent := left_out(root, reads):
        return (f'{purpose} reads files the sparse checkout {root} leaves out of '
                f'{", ".join(absent)}; check the whole tree out with `{WHOLE}`')
    return None


def require_whole(purpose, root, reads, directory=None):
    if reason := problem(purpose, root, reads, directory):
        raise SystemExit(reason)
