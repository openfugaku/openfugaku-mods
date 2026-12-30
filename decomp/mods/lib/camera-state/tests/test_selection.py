"""Each body's wiring profile selects its camera-state platform part."""
import pytest

from decomp.tools import mod_xp4, mod_xpp

PARTS = {
    'x70-110': (mod_xpp, 'camera-state/exr2'),
    'xe2-411': (mod_xpp, 'camera-state/exr2'),
    'xe2s-111': (mod_xpp, 'camera-state/exr2'),
    'x30-103': (mod_xpp, 'camera-state/exr2'),
    'xt10-131': (mod_xpp, 'camera-state/exr2'),
    'x100t-111': (mod_xpp, 'camera-state/exr2'),
    'xt1-552': (mod_xpp, 'camera-state/exr2'),
    'xt20-211': (mod_xpp, 'camera-state/xpp'),
    'xt30-201': (mod_xp4, 'camera-state/xp4'),
}

# Where the capture controller's own state is located too.
CONTROLLERS = dict.fromkeys(('x70-110', 'xe2-411', 'xe2s-111', 'x30-103', 'xt10-131'), ('camera-state/exr2/controller',))


@pytest.mark.parametrize('target', sorted(PARTS))
def test_the_body_selects_one_part(target):
    resolver, part = PARTS[target]
    resolved = resolver.resolve_libraries([dict(libs=['camera-state'])], target)
    parts = [part, *CONTROLLERS.get(target, ())]
    assert resolved['camera-state']['libs'] == ['libc', 'event', *parts]
    assert sorted(name for name in resolved if name.startswith('camera-state/')) == sorted(parts)


def test_a_body_without_a_binding_selects_no_part():
    resolved = mod_xp4.resolve_libraries([dict(libs=['camera-state'])], 'xe4-201')
    assert [name for name in resolved if name.startswith('camera-state/')] == []
