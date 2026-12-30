"""A front end that draws the menu tables itself sees a catalog's choices as they are now (xpp_menu_property.h).

lib/menu samples a catalog's count when it builds its tables, before a mod has registered a button trigger, and again
only when its own chooser opens. The Focal menu page opens no such chooser: on the X-S10 its REC BUTTON list left out
RAW VIEW ASSIST, the one choice registered at startup (emulator, 2026-12-25). host/property_values_check.c runs the
engine's own functions; without the fresh count it fails.

It also asks for the value in use. Stock's getter answers 0 for a list without one, so the Focal page took the first
recipe as the one in use and MENU/OK on it applied nothing (emulator, 2026-12-26)."""
import re
import subprocess
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]
FUNCTIONS = ('choices_count', 'count_of', 'item_get', 'get_of', 'entry_by_property', 'valued_entry', 'plain_entry',
             'xpp_menu_property_values', 'xpp_menu_property_label', 'xpp_menu_property_allowed', 'xpp_menu_property_current')
FRESH_COUNT = 'if (count) item_counts[(unsigned int)e - xpp_entries] = count;'


def _engine():
    source = (XPP / 'menu_entries.c').read_text()
    found = [re.search(rf'^[a-z][^\n(;]*\b{name}\([^;{{]*\)\n\{{\n.*?\n\}}\n', source, re.S | re.M) for name in FUNCTIONS]
    assert all(found), [name for name, match in zip(FUNCTIONS, found, strict=True) if not match]
    return '\n'.join(match[0] for match in found)


def _run(name, functions):
    check = HostObject(XPP / 'tests/host/property_values_check.c', ('-std=gnu11', '-Wall', '-Wextra', '-Werror'),
                       (HostHeader('engine_functions.h', functions),), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(name, (check,)))
    return subprocess.run([executable], capture_output=True, text=True, timeout=10)


def test_a_catalog_is_counted_when_its_row_is_read():
    result = _run('xpp-property-values', _engine())
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('broken', ['', 'item_counts[(unsigned int)e - xpp_entries] = count;'],
                         ids=['the count of the build', 'a refused count taken'])
def test_the_check_sees_a_wrong_count(broken):
    functions = _engine()
    assert functions.count(FRESH_COUNT) == 1
    result = _run('xpp-property-values-broken', functions.replace(FRESH_COUNT, broken or '(void)count;'))
    assert result.returncode and 'xpp_menu_property_values(CATALOG)' in result.stderr


def test_the_check_sees_the_first_value_taken_for_none():
    functions = _engine()
    answer = 'return current >= 0 && (unsigned int)current < count_of((unsigned int)e) ? current : -1;'
    assert functions.count(answer) == 1
    result = _run('xpp-property-values-first', functions.replace(answer, 'return current >= 0 ? current : (int)get_of((unsigned int)e);'))
    assert result.returncode and 'xpp_menu_property_current(CATALOG)' in result.stderr
