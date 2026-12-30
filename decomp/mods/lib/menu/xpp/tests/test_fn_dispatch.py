"""A button a mod entry owns answers an ordinary stock function, whatever FUNCx it stores.

The X-T20's Fn button stores 1 from the factory, which stock's Fn dispatch (0x14ad9e4) handles
before it opens any chooser; the entry's chooser then never opened.
"""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]


def test_owned_buttons_take_the_ordinary_path():
    includes = (
        HostHeader('fm_hook.h', '#define FM_HOOK_ENTRY_ARGS(target, handler) extern char target[]\n'
                                '#define FM_CAMERA_UI_TASK 3u\n'
                                '#define XPP_FN_DISPATCH_SLOTS 8u\n#define XPP_FN_DISPATCH_ORDINARY_VALUE 4u\n'),
        HostHeader('xpp_menu_entries.h', '#include "fm_hook.h"\nint xpp_menu_fn_press_owned(unsigned int property);\n'),
        HostHeader('x70_menu.h', 'int x70_menu_rec_without_active_menu(void);\n'),
    )
    flags = ('-std=gnu11', '-Wall', '-Wextra', '-Werror')
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False)
                    for source in (XPP / 'function_dispatch.c', XPP / 'tests/host/fn_dispatch_check.c'))
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('xpp-fn-dispatch', objects))
    subprocess.run([executable], check=True, timeout=10)
