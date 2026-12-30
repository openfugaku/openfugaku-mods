"""STILL MENU RESET puts back the rows mods add to the still menu's tabs, SET-UP RESET the rows that declare it
(xpp_menu_reset.h), and only those.

host/still_rows_check.c runs the engine's own functions."""
import re
import subprocess
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]
FUNCTIONS = 'item_get', 'get_of', 'item_set', 'set_of'


def _engine():
    source = (XPP / 'menu_entries.c').read_text()
    found = [re.search(rf'^static [^\n(;]*\b{name}\([^;{{]*\)\n\{{\n.*?\n\}}\n', source, re.S | re.M) for name in FUNCTIONS]
    assert all(found), [name for name, match in zip(FUNCTIONS, found, strict=True) if not match]
    walk = re.search(r'^enum \{ NO_DEFAULT.*?(?=^#endif)', source, re.S | re.M)
    assert walk
    return '\n'.join(match[0] for match in found) + walk[0]


def _run(name, functions):
    check = HostObject(XPP / 'tests/host/still_rows_check.c', ('-std=gnu11', '-Wall', '-Wextra', '-Werror'),
                       (HostHeader('engine_functions.h', functions),), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(name, (check,)))
    return subprocess.run([executable], capture_output=True, text=True, timeout=10)


def test_each_reset_takes_its_own_rows_and_the_others_stay():
    result = _run('xpp-still-rows', _engine())
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('rule, without, seen', [
    ('NO_DEFAULT && taken(e)', 'NO_DEFAULT && (taken(e) || 1)', 'tools == 3'),
    ('catalog->current(item(e)) < 0', '0', 'recipe == 1'),
    ('while (owned && owned->parent_item)', 'if (0)', 'stamp == 1'),
    ('->set_up_reset) owned = owned->parent_item;', '->set_up_reset) owned = 0;', 'units == 1'),
    ('return owned != 0;', 'return owned || 1;', 'hide == 7'),
], ids=['every tab', 'a deed taken for a value', 'no pages', 'no pages at SET-UP RESET', 'every row at SET-UP RESET'])
def test_the_check_sees_a_missing_rule(rule, without, seen):
    functions = _engine()
    assert functions.count(rule) == 1
    result = _run('xpp-still-rows-broken', functions.replace(rule, without))
    assert result.returncode and seen in result.stderr, result.stderr
