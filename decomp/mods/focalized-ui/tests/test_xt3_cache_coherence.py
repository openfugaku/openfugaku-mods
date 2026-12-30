"""X-T3 5.11: the scanned-out Focal page is the whole Focal render, with the data cache modeled.

On the camera the menu showed only the top half; owner report 2026-11-17. The display controller reads the OSD
planes from DRAM, so a frame the CPU wrote but did not clean to DRAM is scanned out stale. This boots with the
data-cache coherence model over both OSD planes (`coherent_ranges.json`), opens the Focal page and checks that the
LCD controller's DRAM scanout matches the processor's view of the published OSD pixmap over the full height.

Known limit: with the clean of the published frame (`xpp_cache_clean_va` in lib/xpp-osd-publish) removed this test
still passes, because the stock present runs a set/way clean at the end and the model applies a set/way clean to every
tracked line of every core, where a core cleans only its own L1. It does not yet reproduce the camera bug.
"""
import os
import struct
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_FOCAL_PAGE_OUT', ROOT / 'out' / 'xt3_focal_page'))
WIDTH, HEIGHT = 720, 480
BAND = 40
TITLE_RGB = (30, 30, 32)
OPENS = 'FocalXt3_probe'

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000), pytest.mark.timeout(3000)]


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-coherence-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focal-xt3-probe'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    assert inventory.start_mode == 'route'
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog, coherent=True)


def _opens(camera):
    return struct.unpack('<2I', camera.read(camera.mod_address(OPENS), 8))[1]


def test_scanned_out_page_is_the_whole_focal_render(camera):
    camera.capture()
    before = camera._frame['sequence']
    camera.press('menu_ok', until=lambda: _opens(camera) == 1, description='the Focal page to open')
    camera.wait_until(lambda: camera._frame['sequence'] != before and camera.pixels((400, 4, 401, 5))[0] == TITLE_RGB,
                      'the Focal title band on the LCD')
    camera.capture().save(str(OUT / 'coherence_focal_page.png'))
    frame = camera._frame
    assert (frame['width'], frame['height']) == (WIDTH, HEIGHT)
    scanout = frame['state']
    assert scanout['format'] == 'abgr8888-straight', scanout
    scanned = bytes(frame['rgba'])
    pixmap = camera.read(int(scanout['source'], 16), WIDTH * HEIGHT * 4)
    # The frame words hold memory bytes A, B, G, R; the Focal page is opaque.
    bad = []
    for top in range(0, HEIGHT, BAND):
        wrong = 0
        for y in range(top, top + BAND):
            for x in range(0, WIDTH, 4):
                at = (y * WIDTH + x) * 4
                a, b, g, r = pixmap[at:at + 4]
                if a != 255 or scanned[at:at + 3] != bytes((r, g, b)):
                    wrong += 1
        if wrong > BAND * WIDTH // 4 // 100:
            bad.append((top, wrong))
    assert not bad, f'rows (band top, mismatching samples) scanned out differ from the Focal render: {bad}'
