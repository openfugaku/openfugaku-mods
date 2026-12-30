"""Run the host C manifest checks."""

import sys

from decomp.tools import build_progress
from tools.ctest.ninja_cli import main
from tools.ctest.run import repository_root


if __name__ == "__main__":
    with build_progress.session(repository_root(), "host C checks"):
        raise SystemExit(main(sys.argv[1:]))
