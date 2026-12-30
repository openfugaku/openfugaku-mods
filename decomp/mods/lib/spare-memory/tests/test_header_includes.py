"""Python-built checks that take x70_spare_memory.h also take the header it includes from lib/memory.

They list include directories by hand, and a change to the header selects the tests beside it, not theirs.
tools/ctest/includes.py checks the c-tests.json manifests.
"""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[5]


def names_include(source, library):
    """Whether Python source spells lib/<library>/include, or lists the library beside a joined 'include'."""
    if re.search(rf'''['"/]{library}/include\b''', source):
        return True
    return bool(re.search(rf'''['"]{library}['"]''', source)
                and re.search(r'''/ ['"]include['"]''', source)
                and not re.search(r'''libs['"]?\]?\s*==?''', source))


def test_users_of_the_header_name_lib_memory():
    listed = subprocess.run(['git', 'grep', '-l', '--untracked', 'spare-memory', '--', 'decomp/**.py', 'tools/**.py'],
                            cwd=ROOT, check=True, capture_output=True, text=True).stdout.split()
    sources = {name: (ROOT / name).read_text() for name in listed if ROOT / name != Path(__file__).resolve()}
    users = {name for name, source in sources.items() if names_include(source, 'spare-memory')}
    assert 'decomp/mods/lib/nand-backup/tests/test_poll.py' in users
    assert not sorted(name for name in users if not names_include(sources[name], 'memory')), \
        "add lib/memory's include directory: x70_spare_memory.h includes fm_memory_plan.h"
