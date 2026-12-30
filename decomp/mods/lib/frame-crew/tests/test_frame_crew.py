"""Host check of a frame's crew sharing out rows, on a provider made of host threads."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIBRARY = Path(__file__).resolve().parents[1]
ROOT = LIBRARY.parents[3]


def test_frame_crew_rows():
    flags = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-O2')
    includes = (LIBRARY / 'include', LIBRARY.parent / 'row-crew/include')
    sources = (LIBRARY / 'frame_crew.c', LIBRARY / 'tests/frame_crew_check.c')
    objects = tuple(HostObject(path, flags, includes, optional_warnings=False) for path in sources)
    binary = HostBuilder(ROOT, cc='/usr/bin/cc').build_check(HostLink('frame-crew', objects))
    subprocess.run([str(binary)], check=True)
