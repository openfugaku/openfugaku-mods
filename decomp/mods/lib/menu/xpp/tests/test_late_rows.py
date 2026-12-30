"""A mod's page whose rows come after the menu tables were built is in its list all the same.

The engine builds its tables in the boot table walk, before the mods start. HIDE FILMS lists the films that lib/films
knows, and they register later: on the X-S10 3.11 the page had no row when it was counted (0.2 s after the start, the
films came at 0.4 s), was left out of SET UP and never counted again (emulator, 2026-12-28).

host/late_rows_check.c runs the engine's own functions."""
import re
import subprocess
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]
FUNCTIONS = ('page_has_declared_rows', 'page_filled', 'page_placed', 'build_list_rows', 'entry_request',
             'menucom_request_hook')
PLACED = 'int on_list = page_placed(p) &&'
AGAIN = '    if (!page_rows_of[p]) refresh_page(p);\n'
HIDDEN = 'if (e < page_count && !page_filled(e)) {'


def _engine():
    source = (XPP / 'menu_entries.c').read_text()
    found = [re.search(rf'^(?:static )?\w[\w ]*[ *]{name}\([^;{{]*\)(?:\n\{{\n.*?\n\}}\n| \{{[^\n]*\}}\n)', source,
                       re.S | re.M) for name in FUNCTIONS]
    assert all(found), [name for name, match in zip(FUNCTIONS, found, strict=True) if not match]
    return '\n'.join(match[0] for match in found)


def _run(name, functions):
    flags = '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-pointer-to-int-cast', '-Wno-unused-function'
    check = HostObject(XPP / 'tests/host/late_rows_check.c', flags,
                       (HostHeader('engine_functions.h', functions), HostHeader('xpp_menu_header.h', ''),
                        XPP / 'include'), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(name, (check,)))
    return subprocess.run([executable], capture_output=True, text=True, timeout=10)


def test_a_page_whose_rows_come_later_keeps_its_place():
    result = _run('xpp-late-rows', _engine())
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('rule, broken, seen', [
    (PLACED, 'int on_list = page_rows_of[p] &&', 'the_list_is_the_same'),
    (AGAIN, '', 'page_rows_of[FILMS] == 1|XPP_MENU_ROW_ENABLED'),
    (HIDDEN, 'if (0) {', 'XPP_MENU_ROW_HIDDEN'),
], ids=['left out of the list', 'never counted again', 'shown while it is empty'])
def test_the_check_sees_a_broken_rule(rule, broken, seen):
    functions = _engine()
    assert rule in functions
    result = _run('xpp-late-rows-broken', functions.replace(rule, broken))
    assert result.returncode and re.search(seen, result.stderr), result.stderr
