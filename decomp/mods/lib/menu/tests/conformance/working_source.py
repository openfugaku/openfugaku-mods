"""Current checkout inputs for emulator tests; no exports or version pinning."""
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
import sys


LAUNCHER = """import pathlib, runpy, sys
args=sys.argv[1:]
sys.argv=args
if args[0]=='-m':
    sys.argv=[args[1],*args[2:]]
    runpy.run_module(args[1],run_name='__main__',alter_sys=True)
else:
    runpy.run_path(args[0],run_name='__main__')
"""


class WorkingSource:
    def __init__(self, repo):
        self.root = Path(repo).resolve()
        self.provenance = {
            "root": str(self.root), "mode": "working-checkout",
            "head": subprocess.check_output(["git", "-C", str(self.root), "rev-parse", "HEAD"], text=True).strip(),
            "launcher_sha256": sha256(LAUNCHER.encode()).hexdigest(),
        }

    def environment(self):
        env = dict(os.environ)
        env.pop("X70_BUILD_EXPORT", None)
        env["PYTHONPATH"] = os.pathsep.join((str(self.root), str(self.root / "native/python"),
                                            str(self.root / "decomp/tools")))
        return env

    def command(self, *args):
        return [sys.executable, "-c", LAUNCHER, *map(str, args)]
