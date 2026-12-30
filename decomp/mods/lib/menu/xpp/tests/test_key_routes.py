"""A joystick push keeps its own press route while MENU/OK or system events arrive."""
import json
import re
import subprocess
from pathlib import Path

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]
MODS = XPP.parents[2]


def test_joystick_push_and_menu_ok_keep_independent_press_routes(tmp_path):
    source = (XPP / 'menu_entries.c').read_text()
    route = re.search(r'^enum \{ ROUTE_SAME = .*?\nstruct key_route \{[^}]*\};', source, re.M)
    limits = re.search(r'^enum \{ KEY_CODE_LIMIT = .*?^};', source, re.S | re.M)
    handler = re.search(r'^int xpp_menu_entries_key\([^;{]*\)\n\{\n.*?\n}\n', source, re.S | re.M)
    assert route and limits and handler
    facts = json.loads((MODS / 'targets/xt30ii-204.json').read_text())['defines']
    check = '''#include <assert.h>
#include "engine_routes.h"
static struct key_route key_routes[ROUTE_KEYS];
static int refused, consume;
static unsigned int next_code;
volatile unsigned int xpp_menu_routed_keys;
/* The activation callback's answer for this press: rewritten, or consumed. */
static int key_press(unsigned int *code, unsigned int phase, struct key_route *route)
{
    (void)phase;
    route->repeat = route->release = consume ? ROUTE_CONSUME : next_code;
    if (!consume) *code = next_code;
    return consume;
}
#include "engine_handler.h"
static void event(unsigned int input, unsigned int phase, unsigned int output, int taken)
{
    unsigned int code = input;
    assert(xpp_menu_entries_key(&code, phase) == taken);
    assert(code == output);
}
int main(void)
{
    next_code = 4;
    event(XPP_MENU_STICK_PUSH, 0, 4, 0);
    next_code = 5;
    event(1, 0, 5, 0);
    event(0x2000, 0, 0x2000, 0);
    event(XPP_MENU_STICK_PUSH, 0x400, 4, 0);
    event(1, 0x800, 5, 0);
    event(XPP_MENU_STICK_PUSH, 0x800, 4, 0);
    event(XPP_MENU_STICK_PUSH, 0x800, XPP_MENU_STICK_PUSH, 0);
    consume = 1;
    event(XPP_MENU_STICK_PUSH, 0, XPP_MENU_STICK_PUSH, 1);
    consume = 0;
    next_code = 4;
    event(1, 0, 4, 0);
    event(XPP_MENU_STICK_PUSH, 0x800, XPP_MENU_STICK_PUSH, 1);
    event(1, 0x400, 4, 0);
    event(1, 0x800, 4, 0);
    return 0;
}
'''
    path = tmp_path / 'key_routes_check.c'
    path.write_text(check)
    flags = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-DXPP_MENU_STICK_EVENTS=1',
             f'-DXPP_MENU_STICK_PUSH={facts["XPP_MENU_STICK_PUSH"]}')
    headers = (HostHeader('engine_routes.h', route[0] + '\n' + limits[0]),
               HostHeader('engine_handler.h', handler[0]))
    obj = HostObject(path, flags, headers, optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('xpp-joystick-routes', (obj,)))
    subprocess.run([executable], check=True, timeout=10)
