"""The playback bridge rejects stale menu nodes and preserves distinct joystick inputs."""
import ctypes
import json
import shutil
import subprocess
from pathlib import Path

import pytest

XP4 = Path(__file__).resolve().parents[1]
MENU = XP4.parent
MODS = MENU.parents[1]
pytestmark = pytest.mark.skipif(shutil.which('gcc') is None, reason='needs a host C compiler')


class Position(ctypes.Structure):
    _fields_ = [('table', ctypes.c_uint), ('row', ctypes.c_uint)]


@pytest.fixture()
def playback(tmp_path):
    defines = json.loads((MODS / 'targets/xt30ii-204.json').read_text())['defines']
    (tmp_path / 'x70_menu.h').write_text('#include "xpp_menu_entries.h"\n')
    (tmp_path / 'xpp_menu_header.h').write_text('')
    stock = tmp_path / 'stock.c'
    stock.write_text('''#include <stdint.h>
volatile unsigned char ui_mode, menu_open;
uint32_t menu_node[3];
char ui_screen_request[8];
const char setup_connect_table[4] = {0};
unsigned int menu_redraws, presents, display_index;
int route_result, no_display;
uint8_t test_route[10];
void ui_screen_request_send(void *request) { if (request == ui_screen_request) ++menu_redraws; }
int osd_display_route(uint8_t route[10]) {
    for (unsigned int i = 0; i < 10; ++i) route[i] = test_route[i];
    return route_result;
}
void *osd_display_handle(unsigned int index) {
    display_index = index;
    return no_display ? 0 : (void *)(uintptr_t)(index + 1);
}
void osd_queue_present(void (*complete)(void), void *display) {
    if (!complete && display == (void *)(uintptr_t)(display_index + 1)) ++presents;
}
''')
    library = tmp_path / 'playback.so'
    flags = [f'-D{name}={value}' for name, value in defines.items() if name.startswith('XPP_MENU_STICK_')]
    subprocess.run(['gcc', '-std=gnu11', '-shared', '-fPIC', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-DXP4_TARGET=1', *flags, '-I', str(tmp_path), '-I', str(MENU / 'xpp/include'),
                    str(XP4 / 'playback.c'), str(stock), '-o', str(library)], check=True)
    lib = ctypes.CDLL(str(library))
    lib.xpp_menu_stick_button.argtypes = [ctypes.POINTER(ctypes.c_uint)]
    lib.xpp_menu_stick_button.restype = ctypes.c_uint
    lib.xpp_menu_playback_position.argtypes = [ctypes.POINTER(Position)]
    lib.defines = defines
    return lib


def value(lib, name, kind=ctypes.c_uint):
    return kind.in_dll(lib, name)


def mode(lib, current, active):
    value(lib, 'ui_mode', ctypes.c_ubyte).value = current
    value(lib, 'menu_open', ctypes.c_ubyte).value = active


def test_playback_context_ignores_closed_or_foreign_menu_nodes(playback):
    node = (ctypes.c_uint * 3).in_dll(playback, 'menu_node')
    table = ctypes.addressof((ctypes.c_char * 4).in_dll(playback, 'setup_connect_table')) & 0xffffffff
    node[0], node[2] = table, 7
    for current in (0, 3, 4, 5, 6, 255):
        for active in (0, 1, 2, 255):
            mode(playback, current, active)
            assert bool(playback.xpp_menu_playing()) == (current == 4 and active == 0)
            assert bool(playback.xpp_menu_playback_pending()) == (current in (4, 6) and active == 0)
            assert bool(playback.xpp_menu_connection_open()) == (current in (3, 4, 5, 6) and active == 1)
            out = Position(0x1234, 99)
            expected = current in (4, 6) and active == 1
            assert bool(playback.xpp_menu_playback_position(ctypes.byref(out))) == expected
            assert (out.table, out.row) == ((table, 7) if expected else (0x1234, 99))
    mode(playback, 6, 1)
    node[0] = table + 4
    assert not playback.xpp_menu_connection_open()


def test_joystick_directions_and_push_have_independent_held_bits(playback):
    facts = playback.defines
    codes = {name: int(facts[f'XPP_MENU_STICK_{name}'], 0) for name in ('UP', 'RIGHT', 'DOWN', 'LEFT', 'PUSH')}
    mapped = dict(UP=2, RIGHT=5, DOWN=3, LEFT=4, PUSH=1)
    bits = set()
    for raw in range(codes['UP'], codes['PUSH'] + 1):
        code = ctypes.c_uint(raw)
        bit = playback.xpp_menu_stick_button(ctypes.byref(code))
        assert bit and not (bit & (bit - 1)) and bit not in bits
        bits.add(bit)
        name = next((name for name, event in codes.items() if event == raw), None)
        assert code.value == (mapped[name] if name else raw)
    for raw in (0, 1, codes['UP'] - 1, codes['PUSH'] + 1, 0x2000):
        code = ctypes.c_uint(raw)
        assert not playback.xpp_menu_stick_button(ctypes.byref(code))
        assert code.value == raw


def test_redraw_uses_the_active_picture_display_and_never_changes_mode(playback):
    route = (ctypes.c_ubyte * 10).in_dll(playback, 'test_route')
    mode(playback, 4, 0)
    route[2] = 1
    playback.xpp_menu_redraw_overlay()
    assert value(playback, 'presents').value == 1
    assert value(playback, 'display_index').value == 0
    route[3] = 1
    playback.xpp_menu_redraw_overlay()
    assert value(playback, 'presents').value == 2
    assert value(playback, 'display_index').value == 1
    value(playback, 'route_result', ctypes.c_int).value = -1
    playback.xpp_menu_redraw_overlay()
    value(playback, 'route_result', ctypes.c_int).value = 0
    route[2], route[4] = 0, 1
    playback.xpp_menu_redraw_overlay()
    route[2] = 1
    value(playback, 'no_display', ctypes.c_int).value = 1
    playback.xpp_menu_redraw_overlay()
    assert value(playback, 'presents').value == 2
    for current in (3, 4, 5, 6):
        mode(playback, current, 1)
        playback.xpp_menu_redraw_overlay()
        assert value(playback, 'ui_mode', ctypes.c_ubyte).value == current
    assert value(playback, 'menu_redraws').value == 4
    for current in (3, 5, 6):
        mode(playback, current, 0)
        playback.xpp_menu_redraw_overlay()
    assert value(playback, 'menu_redraws').value == 4
    assert value(playback, 'presents').value == 2
