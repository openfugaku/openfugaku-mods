"""Confine a Ninja action to the checkout files it declares (Linux Landlock).

The graph writes each runner edge's declared inputs to a list file. With
FUJIMOD_ACTION_SANDBOX=1 the action runner starts the command under a Landlock
ruleset in which, inside the checkout, only those files can be read:

- everything outside the checkout stays readable (system, toolchains' targets,
  temporary directories, a build root elsewhere);
- the platform trees `.venv`, `.tools` and `.git`, and the checked-input LFS
  tree, are readable, as tools.check_ninja_actions treats them;
- build output under `out/` is readable: generated files are checked by the
  graph's own dependencies, not by this source-read rule;
- every directory in the checkout can be listed, so path lookups and
  existence checks behave as before; reading a file's contents needs a
  declaration (a declared directory admits everything below it);
- the `__pycache__` beside a declared Python module is readable, because its
  bytecode is derived from that module and validated against it.

A read outside the declaration fails with a permission error, which fails the
action.

FUJIMOD_ACTION_SANDBOX=audit refuses nothing: every Python process an action
starts logs each checkout file it reads outside the same rules to
FUJIMOD_ACTION_SANDBOX_LOG, one JSON line per file, on any platform. One build
then lists every undeclared Python read at once (`python -m
decomp.tools.action_sandbox report LOG`), where the enforcing sandbox stops at
the first. Reads by other programs, such as compilers, are not logged. macOS has no comparable mechanism with an acceptable cost (its profile
compiler takes seconds for the module closures Python steps declare), so the
sandbox is Linux only and the variable does nothing elsewhere.
"""

import ctypes
import importlib.util
import json
import os
from pathlib import Path
import stat
import sys

ENV = "FUJIMOD_ACTION_SANDBOX"
LOG = "FUJIMOD_ACTION_SANDBOX_LOG"
AUDIT_HOOK = Path(__file__).resolve().parent / "action_sandbox_audit"
CHECKOUT = Path(__file__).resolve().parents[2]
PLATFORM_TREES = (".venv", ".tools", ".git", "research/hardware", "out")

_CREATE_RULESET, _ADD_RULE, _RESTRICT_SELF = 444, 445, 446
_RULE_PATH_BENEATH = 1
_READ_FILE, _READ_DIR = 1 << 2, 1 << 3
READ = _READ_FILE | _READ_DIR
# Moving or linking a file to another directory: refused under any ruleset that does not name it.
_REFER = 1 << 13
_PR_SET_NO_NEW_PRIVS = 38


class _Ruleset(ctypes.Structure):
    _fields_ = [("handled_access_fs", ctypes.c_uint64)]


class _PathBeneath(ctypes.Structure):
    _pack_ = 1
    _fields_ = [("allowed_access", ctypes.c_uint64), ("parent_fd", ctypes.c_int32)]


def enabled():
    return os.environ.get(ENV) == "1"


def auditing():
    return os.environ.get(ENV) == "audit"


def _libc():
    return ctypes.CDLL(None, use_errno=True)


def available():
    """Whether this kernel enforces Landlock and lets a ruleset permit moves between directories (Linux 5.19)."""
    if not sys.platform.startswith("linux"):
        return False
    return _libc().syscall(_CREATE_RULESET, None, 0, 1) >= 2


def around(*hidden):
    """(path, access) pairs that admit everything outside these directories: every sibling along their paths."""
    pairs = []
    hidden = [Path(path) for path in hidden]
    above = {parent for path in hidden for parent in path.parents}
    for parent in sorted(above):
        try:
            names = os.listdir(parent)
        except OSError:
            continue
        pairs.append((os.fspath(parent), _READ_DIR))
        for name in names:
            sibling = parent / name
            if sibling not in above and sibling not in hidden and not sibling.is_symlink():
                pairs.append((os.fspath(sibling), READ))
    return pairs


def rules(declared, checkout=None):
    """(path, access) pairs that admit exactly what an action may read.

    Paths are strings: a Python step declares thousands, and Path objects
    would cost more than the kernel's work."""
    checkout = Path(CHECKOUT if checkout is None else checkout)
    pairs = around(checkout)
    root = os.fspath(checkout)
    pairs.append((root, _READ_DIR))
    # No file-system calls per declared path here: `confine` opens each one
    # once, skips what is missing, follows symlinks to their targets and
    # drops listing access from files.
    for tree in PLATFORM_TREES:
        pairs.append((os.path.join(root, tree), _READ_FILE | _READ_DIR))
    inside = root + os.sep
    for path in declared:
        if not path.startswith(inside):
            continue
        pairs.append((path, _READ_FILE | _READ_DIR))
        if path.endswith(".py"):
            pairs.append((os.path.join(os.path.dirname(path), "__pycache__"), _READ_FILE | _READ_DIR))
    return list(dict.fromkeys(pairs))


def read_declared(listing, launch):
    """The declared paths a runner edge's list file names, made absolute."""
    launch = os.path.abspath(launch)
    with open(listing) as stream:
        return [os.path.normpath(os.path.join(launch, item)) for item in json.load(stream)]


def confine(pairs):
    """Restrict this process (and what it executes) to `pairs`. Call in the child."""
    libc = _libc()
    attr = _Ruleset(READ | _REFER)
    ruleset = libc.syscall(_CREATE_RULESET, ctypes.byref(attr), ctypes.sizeof(attr), 0)
    if ruleset < 0:
        raise OSError(ctypes.get_errno(), "landlock_create_ruleset")
    try:
        for path, access in ((os.sep, _REFER), *pairs):
            try:
                handle = os.open(path, os.O_PATH | os.O_CLOEXEC)
            except OSError:
                continue
            try:
                # Listing access only applies to a directory. The handle
                # names a symlink's target, so the rule admits the target.
                if not stat.S_ISDIR(os.fstat(handle).st_mode):
                    access &= ~_READ_DIR
                rule = _PathBeneath(access, handle)
                if libc.syscall(_ADD_RULE, ruleset, _RULE_PATH_BENEATH, ctypes.byref(rule), 0) < 0:
                    raise OSError(ctypes.get_errno(), f"landlock_add_rule {path}")
            finally:
                os.close(handle)
        if libc.prctl(_PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0:
            raise OSError(ctypes.get_errno(), "prctl(PR_SET_NO_NEW_PRIVS)")
        if libc.syscall(_RESTRICT_SELF, ruleset, 0) < 0:
            raise OSError(ctypes.get_errno(), "landlock_restrict_self")
    finally:
        os.close(ruleset)


def audit_environment(listing, launch):
    """The environment that makes an action's Python processes log undeclared
    reads, or None when not auditing."""
    if not listing or not auditing():
        return None
    log = os.environ.get(LOG)
    if not log:
        raise SystemExit(f"{ENV}=audit needs {LOG}, the file to log reads to")
    path = os.pathsep.join(filter(None, (os.fspath(AUDIT_HOOK), os.environ.get("PYTHONPATH"))))
    return dict(os.environ, PYTHONPATH=path, FUJIMOD_ACTION_SANDBOX_LOG=os.path.abspath(log),
                FUJIMOD_ACTION_DECLARED=os.path.abspath(listing),
                FUJIMOD_ACTION_LAUNCH=os.fspath(launch), FUJIMOD_ACTION_CHECKOUT=os.fspath(CHECKOUT),
                FUJIMOD_ACTION_PLATFORM_TREES=os.pathsep.join(PLATFORM_TREES))


def audit_here(environment):
    """Audit this interpreter as `audit_environment` audits a child: for a
    step the runner performs in its own process. The environment stays set,
    so the programs the step starts log their reads too."""
    os.environ.update(environment)
    spec = importlib.util.spec_from_file_location("_action_sandbox_audit",
                                                  AUDIT_HOOK / "sitecustomize.py")
    spec.loader.exec_module(importlib.util.module_from_spec(spec))


def report(log):
    """Each undeclared path in an audit log with the commands that read it."""
    readers = {}
    with open(log) as stream:
        for line in stream:
            record = json.loads(line)
            readers.setdefault(record["path"], set()).add(" ".join(record["command"]))
    return {path: sorted(commands) for path, commands in sorted(readers.items())}


def main(argv=None):
    arguments = sys.argv[1:] if argv is None else argv
    if len(arguments) != 2 or arguments[0] != "report":
        raise SystemExit("usage: python -m decomp.tools.action_sandbox report LOG")
    for path, commands in report(arguments[1]).items():
        print(path)
        for command in commands:
            print("    " + command)
    return 0


def preexec(listing, launch):
    """A subprocess `preexec_fn` confining the command, or None when off.

    The rules are computed in the parent; the child only makes syscalls."""
    if not listing or not enabled() or not sys.platform.startswith("linux"):
        return None
    if not available():
        raise SystemExit(f"{ENV}=1 needs a Linux kernel with Landlock")
    pairs = rules(read_declared(listing, launch))
    return lambda: confine(pairs)


if __name__ == "__main__":
    raise SystemExit(main())
