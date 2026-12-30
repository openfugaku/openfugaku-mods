"""Log the checkout files a Python action reads without declaring them.

`decomp.tools.action_sandbox` puts this directory first on PYTHONPATH when
FUJIMOD_ACTION_SANDBOX=audit, so every Python process an action starts loads
it, and the runner loads it into its own interpreter for a step it performs
itself. It admits the same reads as the Landlock ruleset (outside the
checkout, the platform trees, declared files and directories, a declared
module's `__pycache__`) and appends one JSON line per other file it reads to
FUJIMOD_ACTION_SANDBOX_LOG. It never refuses a read. It imports nothing from
the checkout, so loading it reads nothing an action would have to declare.
"""

import json
import os
import sys


def _install():
    listing = os.environ.get("FUJIMOD_ACTION_DECLARED")
    log = os.environ.get("FUJIMOD_ACTION_SANDBOX_LOG")
    checkout = os.environ.get("FUJIMOD_ACTION_CHECKOUT")
    trees = os.environ.get("FUJIMOD_ACTION_PLATFORM_TREES", "")
    if not (listing and log and checkout):
        return
    realpath = os.path.realpath
    root = realpath(checkout)
    inside = root + os.sep
    launch = os.environ.get("FUJIMOD_ACTION_LAUNCH", root)
    with open(listing) as stream:
        declared = [os.path.normpath(os.path.join(launch, item)) for item in json.load(stream)]
    admitted = {realpath(os.path.join(root, tree)) for tree in trees.split(os.pathsep) if tree}
    for path in declared:
        admitted.add(realpath(path))
        if path.endswith(".py"):
            admitted.add(realpath(os.path.join(os.path.dirname(path), "__pycache__")))
    reported = set()
    name = os.path.basename(listing)
    command = [os.path.basename(sys.executable), *sys.argv[:3]]

    def undeclared(path):
        if not path.startswith(inside):
            return False
        probe = path
        while probe != root:
            if probe in admitted:
                return False
            probe = os.path.dirname(probe)
        return True

    busy = []

    def hook(event, args):
        if event != "open" or not args or busy:
            return
        busy.append(True)
        try:
            _check(args)
        finally:
            busy.pop()

    def _check(args):
        path, flags = args[0], args[2] if len(args) > 2 else 0
        if isinstance(path, int) or path is None:
            return
        if isinstance(flags, int) and flags & os.O_ACCMODE == os.O_WRONLY:
            return
        try:
            path = realpath(os.fsdecode(path))
        except (TypeError, ValueError):
            return
        if path in reported or not undeclared(path) or not os.path.isfile(path):
            return
        reported.add(path)
        record = json.dumps(dict(path=os.path.relpath(path, root), declared=name,
                                 command=command, cwd=os.getcwd()), separators=(",", ":"))
        descriptor = os.open(log, os.O_WRONLY | os.O_APPEND | os.O_CREAT, 0o644)
        try:
            os.write(descriptor, (record + "\n").encode())
        finally:
            os.close(descriptor)

    sys.addaudithook(hook)


_install()
