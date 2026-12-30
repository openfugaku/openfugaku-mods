"""The Fn choosers share one set of records: each chooser opens with its own title and values
(host/chooser_records_check.c runs the engine's own functions)."""
import re
import subprocess
from pathlib import Path

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]
FUNCTIONS = ('chooser_records', 'fn_open_chooser_hook')
WRITE = '    chooser_records((unsigned int)e);\n'


def _engine():
    source = (XPP / 'menu_entries.c').read_text()
    found = [re.search(rf'^[a-z][^\n(;]*\b{name}\([^;{{]*\)\n\{{\n.*?\n\}}\n', source, re.S | re.M) for name in FUNCTIONS]
    assert all(found), [name for name, match in zip(FUNCTIONS, found, strict=True) if not match]
    return '\n'.join(match[0] for match in found)


def _run(name, functions):
    check = HostObject(XPP / 'tests/host/chooser_records_check.c', ('-std=gnu11', '-Wall', '-Wextra', '-Werror'),
                       (HostHeader('engine_functions.h', functions),), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(name, (check,)))
    return subprocess.run([executable], capture_output=True, text=True, timeout=10)


def test_each_chooser_opens_with_its_own_texts():
    result = _run('xpp-chooser-records', _engine())
    assert result.returncode == 0, result.stderr


def test_the_check_sees_the_last_choosers_texts():
    functions = _engine()
    assert functions.count(WRITE) == 1
    late = functions.replace(WRITE, '').replace('    xpp_menu_fn_virtual_entry = -1;\n', WRITE + '    xpp_menu_fn_virtual_entry = -1;\n')
    result = _run('xpp-chooser-records-late', late)     # written after stock has opened the menu
    assert result.returncode and 'shows' in result.stderr
