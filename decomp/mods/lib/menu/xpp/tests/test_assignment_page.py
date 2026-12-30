"""Every button's assignment list shows its page and total past page 9, not only Fn1's.

host/assignment_page_check.c runs the engine's own function."""
import re
import subprocess
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]


def _engine():
    source = (XPP / 'menu_entries.c').read_text()
    found = re.search(r'^static int draw_extended_assignment_page\([^;{]*\)\n\{\n.*?\n\}\n', source, re.S | re.M)
    assert found
    # The camera's pointers are 32-bit words; the host's object address is wider.
    return found[0].replace('unsigned int object', 'uintptr_t object', 1)


def _run(name, functions):
    check = HostObject(XPP / 'tests/host/assignment_page_check.c',
                       ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-pointer-to-int-cast'),
                       (HostHeader('engine_functions.h', functions),), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(name, (check,)))
    return subprocess.run([executable], capture_output=True, text=True, timeout=10)


def test_every_button_shows_its_page_and_total():
    result = _run('xpp-assignment-page', _engine())
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('rule, without, seen', [
    ('if (!ready ||', 'if (caller != 0x240585c || !ready ||', 'title[n][0]'),
    ('node[0] != (unsigned int)table', '0', '0x8b2, 9, 90, 15'),
    ('origin[0] != 90', '0', '0x96e'),
], ids=['only Fn1', 'any list', 'any title'])
def test_the_check_sees_a_missing_rule(rule, without, seen):
    functions = _engine()
    assert functions.count(rule) == 1
    result = _run('xpp-assignment-page-broken', functions.replace(rule, without))
    assert result.returncode and seen in result.stderr, result.stderr
