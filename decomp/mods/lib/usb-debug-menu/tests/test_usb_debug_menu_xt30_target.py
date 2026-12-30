"""X-T30 2.01 selects the shared X70-compatible USB-debug frontend on XP4."""

from decomp.tools import mod_xp4


def test_xt30_201_selects_the_x70_frontend():
    resolved = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'xt30-201')
    assert resolved['usb-debug-menu']['libs'] == ['usb-debug-menu-x70']
    assert resolved['usb-debug-menu-x70']['libs'] == [
        'dev-tools',
        'usb-debug-setting',
    ]


def test_xt30_201_and_xt3_511_select_the_same_frontend():
    xt3 = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'xt3-511')
    xt30 = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'xt30-201')
    assert xt30['usb-debug-menu']['libs'] == xt3['usb-debug-menu']['libs']
