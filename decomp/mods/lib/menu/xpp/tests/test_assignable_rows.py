"""A row of a page on a page (FILM EFFECTS > HALATION > STRENGTH) is a function of a button where the target takes worded
settings; elsewhere the lists stay as they are.

host/assignable_rows_check.c runs the engine's own rule."""
import re
import subprocess
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]


@pytest.mark.parametrize('defines', [('-DNESTED=1', '-DFM_BUTTONS_TAKE_WORDED_SETTINGS'), ('-DNESTED=0',)],
                         ids=['worded settings', 'other targets'])
def test_rows_a_button_can_be_given(defines):
    rule = re.search(r'^static int assignable_entry\([^;{]*\)\n\{\n.*?\n\}\n', (XPP / 'menu_entries.c').read_text(),
                     re.S | re.M)
    check = HostObject(XPP / 'tests/host/assignable_rows_check.c',
                       ('-std=gnu11', '-Wall', '-Wextra', '-Werror', *defines),
                       (HostHeader('engine_functions.h', rule[0]),), optional_warnings=False)
    executable = HostBuilder(XPP.parents[4], cc='cc').build_check(HostLink('xpp-assignable-rows', (check,)))
    result = subprocess.run([executable], capture_output=True, text=True, timeout=10)
    assert result.returncode == 0, result.stderr
