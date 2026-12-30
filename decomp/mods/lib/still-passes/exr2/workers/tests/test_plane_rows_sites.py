"""The still plane's whole-row cache maintenance at the sites plane_rows_check.c cannot run on the host.

The pass runner's opening maintenance and HALATION's need stock's symbols and the mod's linker records, so their
calls are read from source: each hands fm_still_plane_rows.h whole rows (plane start, height, pitch),
which maintains every row with its padding. CPU0 maintains the plane there in no other way."""
import re
from pathlib import Path

import pytest

MODS = Path(__file__).resolve().parents[5]
PLANE = {   # file, function: its calls
    ('lib/still-passes/exr2/encode.c', 'run_passes'):
        ['(void *)(plane->address & ~UNCACHED_ALIAS), plane->height, plane->pitch, FM_CACHES_CLEAN_INVALIDATE'],
    ('lib/still-passes/exr2/encode.c', 'warp_plane'): ['base, height, plane->pitch, FM_CACHES_CLEAN_INVALIDATE'],
    ('lib/still-passes/exr2/finish.c', 'finish'):
        ['(void *)(plane.address & ~STILL_PASSES_EXR2_UNCACHED_ALIAS), plane.height, plane.pitch, FM_CACHES_CLEAN_INVALIDATE'],
    ('lib/still-passes/exr2/workers/light.c', 'publish_rows'):
        ['raster.data - raster_left, raster.height, raster.stride, FM_CACHES_CLEAN_INVALIDATE'],
}


def body(path, function):
    text = (MODS / path).read_text()
    found = re.search(rf'^static [^\n;]*\b{function}\([^;{{]*\)\n\{{\n(.*?)^\}}', text, re.S | re.M)
    assert found, f'{path}: {function} moved; point this test at the function that maintains the plane'
    return found[1]


@pytest.mark.parametrize('site', PLANE, ids=lambda site: site[1])
def test_the_site_maintains_whole_rows_with_their_padding(site):
    text = body(*site)
    calls = [re.sub(r'\s+', ' ', call) for call in re.findall(r'FM_StillPlaneRows_transfer\((.*?)\);', text, re.S)]
    assert calls == PLANE[site]
    assert 'FM_Caches_transferEnclosing' not in text


def test_the_light_pass_maintains_the_plane_before_core1_reads_it_and_after_compositing():
    text = body('lib/still-passes/exr2/workers/light.c', 'apply')
    assert text.count('publish_rows();') == 2
    assert text.index('publish_rows();') < text.index('FM_CoreJobs_submit(')
    assert text.rindex('publish_rows();') > text.index('composite(cells.rows + 1);')
    assert 'raster_left = 2u * saved.x;' in body('lib/still-passes/exr2/workers/light.c', 'develop')
