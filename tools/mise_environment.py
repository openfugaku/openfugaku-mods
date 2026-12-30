"""Run a checkout command inside this checkout's mise environment.

`mise.toml` pins the Rust toolchain, its RUSTUP_HOME and CARGO_HOME, the
compilers and the PATH that builds expect. A command started from a shell
without `mise activate` (or `mise exec --`) sees none of them: Cargo then
finds no default toolchain. Build entry points call `require()` first; outside
the environment it restarts the same command once with `mise env` applied, in
the same working directory, so nested Cargo and compiler runs resolve the
checkout's tools.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
# Set on the restarted command so it never restarts again.
APPLIED = "FUJIMOD_MISE_ENVIRONMENT"


def platform() -> str:
    """The host platform, replaceable in tests without patching the global `sys`."""
    return sys.platform


def environment(mise: str, root: Path = ROOT) -> dict[str, str]:
    """The variables `mise env` sets for `root`."""
    result = subprocess.run([mise, "-C", str(root), "env", "--json"],
                            capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f"`mise env` failed in {root}; run `mise install` there:\n"
                           + (result.stderr or result.stdout).strip())
    return json.loads(result.stdout)


def require(root: Path = ROOT) -> None:
    """Return inside the mise environment of `root`; otherwise restart this command in it."""
    if os.environ.get(APPLIED) == str(root):
        return
    mise = shutil.which("mise")
    if mise is None:
        raise RuntimeError("mise is not on PATH; install it (https://mise.jdx.dev) and run "
                           "`mise install` in this checkout")
    wanted = environment(mise, root)
    if all(os.environ.get(name) == value for name, value in wanted.items()):
        return
    restarted = {**os.environ, **wanted, APPLIED: str(root)}
    command = [sys.executable, *sys.orig_argv[1:]]
    sys.stdout.flush()
    sys.stderr.flush()
    if platform() == "win32":
        sys.exit(subprocess.call(command, env=restarted))
    os.execve(sys.executable, command, restarted)
