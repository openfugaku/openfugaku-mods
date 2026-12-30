"""lib/osd-image on the X-T20 2.11 (../../README.md, "X-Processor Pro"), build-level (no
firmware execution): the X-T20 object code links against the X-T20 twins of the ov48b calls,
and lib/menu/screen-overlays hooks the stock aux-text pass once."""
import json
import struct
import sys
from pathlib import Path

import pytest

MODS = Path(__file__).resolve().parents[4]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import FIRMWARE, available  # noqa: E402

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')

TEST_MOD = Path(__file__).resolve().parent / 'image_test'
AUX = 0x23c2f40                 # overlay_draw_active_aux_text (targets/xt20-211.json)
STOCK_CALLS = {0x26646c0, 0x266460c, 0x26649ec, 0x2664a68, 0x2663148, 0x2663180}


@pytest.fixture(scope='module')
def build():
    from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (TEST_MOD,), region='located-0', mode='image', nonce=None, target=FIRMWARE,
        layout_strict=True, library_root=mod_sd_card_a7.LIBS))
    manifest = json.loads((generation / 'manifest.json').read_text())
    region = next(region for region in manifest['regions'] if region['file'] == 'region.bin')   # the code region
    return manifest, int(region['address'], 16), (generation / region['file']).read_bytes()


def _branch_targets(origin, data):
    for offset in range(0, len(data) - 3, 4):
        word, = struct.unpack_from('<I', data, offset)
        if word >> 24 in (0xeb, 0xea):         # bl / b, always
            delta = (word & 0xffffff) << 2
            if delta & 0x2000000:
                delta -= 0x4000000
            yield origin + offset + 8 + delta


def test_the_aux_pass_is_hooked_once(build):
    manifest, _, _ = build
    hooked = [w for w in manifest['words'] if int(w['address'], 16) == AUX]
    assert len(hooked) == 1, manifest['words']


def test_the_image_code_calls_the_x_t20_twins(build):
    manifest, origin, data = build
    assert 'osd_image_test_status' in manifest['symbols']
    assert STOCK_CALLS <= set(_branch_targets(origin, data))
