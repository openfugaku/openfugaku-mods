"""Only the X-T3 binds the persistent configuration operation on XP4."""

from decomp.tools import mod_xp4


def test_xt30_201_selects_the_xp4_cfgdata_body():
    resolved = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'xt30-201')
    assert 'camera-config/camera/ram-only' in resolved
    assert 'camera-config/camera/persistent' not in resolved


def test_xt3_511_keeps_the_remapped_cfgdata_body():
    resolved = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'xt3-511')
    assert 'camera-config/camera/remapped' in resolved
    assert 'camera-config/camera/persistent' in resolved
    assert 'camera-config/camera/ram-only' not in resolved
