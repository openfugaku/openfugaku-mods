"""lib/menu knows the page an open list of choices belongs to, for the rows declared with XPP_MENU_ENTRY too.

Stock looks a page up by its screen number while a list of one of its rows is open, and draws the page it finds behind
the list. lib/menu gave no answer for these rows, so an X-S10 and its emulator showed a page of stock with an empty box
in place of the choices (2026-12-27). The whole answer, on a finished build and stock's image:
`python -m decomp.tools.menu_page_screens BUILD`.

When the list closes with MENU/OK, stock asks its memory of the number for the row to put the cursor on. A page and the
page above it share the number, so LIGHT LEAKS > COLOR came back to the first row (X-S10, emulator).

A half-press closes the menu, and stock's node keeps the list. It counts for nothing then: the page above a row is the
one Fujimod's menu shows, and stock's searches get stock's pages. Stock makes one while it opens the menu again, before
menu_open is set, to write the parent of SET UP's pages. Our page got it: on an X-S10 SAVE DATA SETTING kept the still
menu's parent in the playback menu (emulator), and on an X-T4 FILM EFFECTS got SET UP as its parent (stock's own
function on a finished build).

host/open_page_check.c runs the engine's own functions."""
import re
import subprocess
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]
FUNCTIONS = 'page_of', 'table_index', 'open_page', 'returned_row_key', 'active_page_opener', 'searched_page'
SEARCH = 'if (!menu_open) return -1;'
CLOSED = 'if (!xpp_menu_context_open(ui_mode, menu_open))\n'
ANSWER = '    return e < 0 ? -1 : page_of((unsigned int)e);\n'
UNTIL_2026_12_27 = '    if (e >= 0 && (unsigned int)e < xpp_entries) return -1;\n'


def _engine():
    source = (XPP / 'menu_entries.c').read_text()
    found = [re.search(rf'^static [\w ]+[ *]{name}\([^;{{]*\)\n\{{\n.*?\n\}}\n', source, re.S | re.M)
             for name in FUNCTIONS]
    assert all(found), [name for name, match in zip(FUNCTIONS, found, strict=True) if not match]
    hook = source[source.index('\nint menu_table_by_key_hook('):]
    numbers = re.search(r'^#elif defined\(XPP_REC_PAGE_INDEX\)\n(.*?)^#else\n(.*?)^#endif\n', hook, re.S | re.M)
    searches = zip(('search', 'search_of_set_up'), numbers.groups(), strict=True)
    return '\n'.join([*(match[0] for match in found), *(
        f'static int {name}(unsigned int *args)\n{{\n    int page;\n{code}    return 0;\n}}\n' for name, code in searches)])


def _run(name, functions):
    # The engine keeps addresses in 32-bit words. The host's are longer; within one array their low halves serve.
    flags = '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-pointer-to-int-cast'
    check = HostObject(XPP / 'tests/host/open_page_check.c', flags,
                       (HostHeader('engine_functions.h', functions), HostHeader('xpp_menu_header.h', ''),
                        XPP / 'include'), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(name, (check,)))
    return subprocess.run([executable], capture_output=True, text=True, timeout=10)


def test_an_open_list_belongs_to_the_page_of_its_row():
    result = _run('xpp-open-page', _engine())
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('rule, broken, seen', [
    (ANSWER, UNTIL_2026_12_27 + ANSWER, 'LEAKS'),
    ('node[2] && node[2] < page_rows_of', 'node[2] < page_rows_of', 'LIGHT_LEAKS], 0, REC_NUMBER'),
    (SEARCH, '', 'found(REC_NUMBER) == REC_NUMBER'),
    (CLOSED, 'if (ui_mode != MODE_REC)\n', 'active_page_opener() == &focals'),
], ids=["no answer for the mods' own rows", 'a row for a page that opens', 'a page while the menu is closed',
        "a closed menu's page above a row of Fujimod's menu"])
def test_the_check_sees_a_broken_rule(rule, broken, seen):
    functions = _engine()
    assert functions.count(rule) == 1
    result = _run('xpp-open-page-broken', functions.replace(rule, broken))
    assert result.returncode and seen in result.stderr, result.stderr
