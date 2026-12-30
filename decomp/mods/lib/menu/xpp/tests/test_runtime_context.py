"""The C context gate rejects forbidden modes and stale closed-menu pointers."""
import ctypes
import json
from pathlib import Path
import subprocess

import pytest

from tools import firmware_registry as registry

INCLUDE = Path(__file__).resolve().parents[1] / 'include'
TARGET = registry.ROOT / 'decomp/mods/targets/xt20-211.json'


@pytest.fixture(scope='module')
def context(tmp_path_factory):
    root = tmp_path_factory.mktemp('context-host')
    source = root / 'context.c'
    source.write_text('''#include "xpp_menu_context.h"
int open_context(unsigned int mode, unsigned int active) {
 return xpp_menu_context_open(mode, active);
}
int page_context(unsigned int mode, unsigned int active, int preparing, int owned) {
 return xpp_menu_context_has_page(mode, active, preparing, owned);
}
''')
    library = root / 'context.so'
    subprocess.run(['cc', '-std=c99', '-shared', '-fPIC', '-I', str(INCLUDE),
                    str(source), '-o', str(library)], check=True)
    result = ctypes.CDLL(str(library))
    result.open_context.argtypes = [ctypes.c_uint, ctypes.c_uint]
    result.page_context.argtypes = [ctypes.c_uint, ctypes.c_uint, ctypes.c_int, ctypes.c_int]
    return result


def test_checked_mode_catalog_and_unknown_active_states(context):
    modes = json.loads(TARGET.read_text())['audit']['modes']
    allowed = {'REC', 'PLAY', 'SETUP_REC', 'SETUP_PLAY'}
    for name, raw in modes.items():
        mode = int(raw, 0) if isinstance(raw, str) else raw
        for active in (0, 1, 2, 255):
            assert bool(context.open_context(mode, active)) == (name in allowed and active == 1), (name, active)
    assert not context.open_context(255, 1)


def test_rec_menu_and_stale_closed_page(context):
    # Reported live MENU samples remain in REC=3. An owned but stale pointer
    # after close must not expose its previous opener/context.
    assert context.open_context(3, 1)
    assert context.page_context(3, 1, 0, 1)
    assert not context.page_context(3, 0, 0, 1)
    assert not context.page_context(3, 0, 1, 1)
    assert not context.page_context(3, 1, 0, 0)
    assert context.page_context(3, 1, 1, 0)
    assert not context.page_context(255, 1, 1, 1)
