"""Refuse to rebuild a Python environment that belongs to another checkout.

    .venv/bin/python -m tools.workspace.own_environment [CHECKOUT]

A worktree may link its ``.venv`` to another checkout's, to run its tools
without an environment of its own. Installing into that environment from the
worktree (``uv sync``, the editable project package, FujiMod's ``.pth``
entries) would point the other checkout's environment at the worktree and
break every process sharing it.
The mise tasks that run uv depend on ``require-own-environment``, which runs
this module only when ``.venv`` is a link, and the FujiMod installer calls
``require`` itself. Exits 1 with the reason when ``CHECKOUT`` (default: the
current directory) does not own its environment.
"""
from pathlib import Path
import sys


def problem(checkout):
    """Why ``checkout`` must not install into its ``.venv``, or None."""
    venv = Path(checkout) / '.venv'
    if not venv.is_symlink():
        return None
    return (f'{venv} links to {venv.resolve()}, another checkout\'s Python environment; '
            'installing into it from here would point that checkout\'s environment at this one. '
            'Work in a checkout that has its own .venv.')


def require(checkout):
    if reason := problem(checkout):
        raise SystemExit(f'Refused: {reason}')


def main(argv=None):
    arguments = sys.argv[1:] if argv is None else argv
    require(Path(arguments[0]) if arguments else Path.cwd())
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
