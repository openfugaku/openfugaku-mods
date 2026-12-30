"""X-T30 2.01 selects the static JSON workspace, X-T3 5.11 keeps the pool."""

from decomp.tools import mod_xp4


def test_xt30_201_selects_the_static_document_workspace():
    resolved = mod_xp4.resolve_libraries([dict(libs=['settings'])], 'xt30-201')
    assert 'settings/xpp/workspace-static' in resolved['settings']['libs']
    assert 'settings/xpp/workspace-pool' not in resolved
    assert 'memory/xp4/graphics' not in resolved


def test_xt3_511_keeps_the_graphics_pool_workspace():
    resolved = mod_xp4.resolve_libraries([dict(libs=['settings'])], 'xt3-511')
    assert 'settings/xpp/workspace-pool' in resolved['settings']['libs']
    assert 'settings/xpp/workspace-pool' in resolved
    assert 'memory/xp4/graphics' in resolved
