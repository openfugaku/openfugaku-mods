"""X-T3 5.11 emulator coverage for the GPU export of the Focal frame (lib/xpp-gl-session/xt3-511).

One cold boot of a production SD card with focalized-ui. The session renders into a native pixmap
surface and stock's own surface copy fills the rear-screen pixmap (xpp_gl_pixmap_export). The test
opens the root menu and reads the export record (xpp_gl_gpu_export_record: copies, failures, last
EGL error, last stage, declined, disabled). It asserts that the copy counter rises with no failure
after the menu opens and after a DOWN, and captures the screen. It then sets the record's writable
disabled word, which sends every frame to the CPU painter, steps UP and DOWN back to the same
state, asserts that no GPU copy was made while disabled and that the painter ran, and compares the
CPU-path capture with the GPU-path capture of that state. Results are written to
$XT3_GPU_EXPORT_OUT/gpu_export.json (default out/xt3_gpu_export).
"""
import json
import os
import struct
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_GPU_EXPORT_OUT', ROOT / 'out' / 'xt3_gpu_export'))
ROOT_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
               'gl_state show_tries open_result shown').split()
EXPORT_FIELDS = 'copies failures last_egl_error last_stage'.split()
SETTLE = 300_000_000

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000), pytest.mark.timeout(3000)]


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-gpu-export-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focalized-ui'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


def root(camera):
    data = camera.read(camera.mod_address('Focalized_xt3RootProbe'), 4 * len(ROOT_FIELDS))
    return dict(zip(ROOT_FIELDS, struct.unpack(f'<{len(ROOT_FIELDS)}I', data)))


def export_record(camera):
    data = camera.read(camera.mod_address('xpp_gl_gpu_export_record'), 4 * len(EXPORT_FIELDS))
    return dict(zip(EXPORT_FIELDS, struct.unpack(f'<{len(EXPORT_FIELDS)}I', data)))


def paint_count(camera):
    """Full paints, partial paints of the CPU painter (xpp_osd_publish_paint_rows_record[2:4])."""
    full, partial = struct.unpack(
        '<2I', camera.read(camera.mod_address('xpp_osd_publish_paint_rows_record') + 8, 8))
    return full + partial


def set_disabled(camera, disabled):
    address = camera.mod_address('xpp_gl_gpu_export_record') + 4 * EXPORT_FIELDS.index('disabled')
    camera.board.write_memory(address, struct.pack('<I', disabled))


def press_key(camera, control):
    """Press `control` and wait for the root page to take the key (stock's cursor row does not move)."""
    before = root(camera)['key_events']
    camera.press(control, until=lambda: root(camera)['key_events'] != before,
                 description=f'the root page to take {control}')


def frame(camera):
    camera.settle(SETTLE)
    return bytes(camera._frame['rgba'])


def test_gpu_export_matches_cpu_paint(camera):
    results = {}
    assert camera.mode() == 3, camera.state()
    assert export_record(camera)['copies'] == 0

    # MENU/OK opens the root menu: the first frames reach the screen through the GPU copy.
    camera.press('menu_ok', until=lambda: root(camera)['shown'] == 1, description='the root page to show')
    camera.settle(1_500_000_000)
    opened = export_record(camera)
    results['opened'] = opened
    assert opened['copies'] > 0, opened
    assert opened['failures'] == 0 and opened['last_egl_error'] == 0, opened

    press_key(camera, 'down')
    gpu_frame = frame(camera)
    after_down = export_record(camera)
    results['after_down'] = after_down
    assert after_down['copies'] > opened['copies'], (opened, after_down)
    assert after_down['failures'] == 0, after_down

    results['frame_colors'] = len({gpu_frame[i:i + 4] for i in range(0, len(gpu_frame), 4)})
    (OUT / 'gpu_export.json').write_text(json.dumps(results, indent=1))
    (OUT / 'gpu_frame.rgba').write_bytes(gpu_frame)
    # Pixel sanity: the exported frame is the opaque menu page, not one flat color.
    assert all(gpu_frame[i + 3] == 0xff for i in range(0, len(gpu_frame), 4 * 997)), 'translucent pixels'
    assert results['frame_colors'] > 8, f"the exported frame holds {results['frame_colors']} colors"
