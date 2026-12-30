"""lib/screen-cache on the X-T20 2.11 (../../README.md, "X-Processor Pro"), build-level (no
firmware execution): the library's "xpp" object builds without lib/screen, keeps the
x70_screen_cache API and the Dev Tools OVERLAY RENDERING row, and links no VGLIB readback."""
import json
import sys
from pathlib import Path

import pytest

MODS = Path(__file__).resolve().parents[4]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import FIRMWARE, available  # noqa: E402

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')

TEST_MOD = Path(__file__).resolve().parent / 'cache_test'


@pytest.fixture(scope='module')
def build():
    from decomp.tools import mod_ninja_xpp
    output = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (TEST_MOD,), target=FIRMWARE, mode='image', region='located-0'))
    manifest = json.loads((output / 'manifest.json').read_text())
    # Code and data regions; the label checks search both.
    return manifest, b''.join((output / region['file']).read_bytes() for region in manifest['regions'])


def test_the_api_builds_without_the_compositor(build):
    manifest, _ = build
    symbols = manifest['symbols']
    assert 'x70_screen_cache_mode' in symbols      # shared: fujimod restores it from its settings
    for name in symbols:
        assert not name.startswith('x70_compositor'), name
        assert 'egl_copy_surface_to_pixmap' not in name and 'render_stage_frame' not in name, name


def test_the_rendering_row_is_a_dev_tools_choice(build):
    manifest, data = build
    assert 'screen_overlay_rendering_item' in manifest['symbols']
    assert 'dev_tools_item' in manifest['symbols']
    # The X-T20 shows the DEVTOOLS parent as DEVELOPER SETTING on its MOD SETTING page.
    for label in (b'OVERLAY RENDERING\0', b'COMPOSITOR\0', b'COPY\0', b'OFF\0', b'DEVELOPER SETTING\0'):
        assert label in data, label
