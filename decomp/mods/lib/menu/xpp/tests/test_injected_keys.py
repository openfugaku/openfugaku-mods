"""An injected key press waits for a finger on a key, not for the USB cable to be pulled out (post.c).

Stock sends the cable as a key event that stays down while it is in. host/injected_keys_check.c runs the cases with
each body target's own fact and the code stock's own key names give the cable.
"""
import json
from pathlib import Path
import subprocess
import sys

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
MODS = XPP.parents[2]
ROOT = XPP.parents[4]
BODIES = (
    ('xs10-311', 'xs10/3.11'),
    ('xt4-212', 'xt4/2.12'),
)
FACT = 'XPP_MENU_USB_CABLE_KEY'


@pytest.mark.skipif(sys.platform == 'darwin', reason='the hook takes its event block as a 32-bit address')
@pytest.mark.parametrize(('target_id', 'catalog_dir'), BODIES)
def test_an_injected_press_waits_for_keys_and_not_for_the_usb_cable(target_id, catalog_dir):
    key_names = ROOT / f'fujimod/catalog/firmware/{catalog_dir}/control-ids.generated.json'
    target = MODS / f'targets/{target_id}.json'
    cable, = (row['event'] for row in json.loads(key_names.read_text())['debug_keys'] if row['name'] == 'USB')
    fact = json.loads(target.read_text())['defines'].get(FACT)
    includes = (HostHeader('target_facts.h', f'#define USB_CABLE {cable}\n' + (f'#define {FACT} {fact}\n' if fact else '')),
                HostHeader('x70_menu.h', 'struct xpp_menu_item;\n'),
                HostHeader('xpp_settings.h', 'int FM_XppUi_started(void);\n'),
                HostHeader('gen/menu_target.generated.h', '#define MENU_UI_MESSAGE_SIZE 0x34u\n'),
                HostHeader('fm_hook.h', '#define FM_HOOK_ENTRY_ARGS(target, handler, ...) extern char target[]\n'
                                        '#define FM_ENTRY_ARGS_STOCK(handler, type) stock_next_event\n'
                                        'struct ui_event;\nint stock_next_event(struct ui_event *event);\n'),
                XPP / 'include', MODS / 'lib/elapsed/include', MODS / 'lib/input/include')
    flags = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-int-to-pointer-cast', '-fno-pie',
             '-include', 'target_facts.h')
    objects = (HostObject(XPP / 'tests/host/injected_keys_check.c', flags, includes, optional_warnings=False),)
    executable = HostBuilder(ROOT, cc='cc').build_check(
        HostLink(f'xpp-injected-keys-{target_id}', objects, flags=('-no-pie',)))
    subprocess.run([executable], check=True, timeout=10)
