"""X-T3 5.11 emulator measurement of what each key and dial step costs the rear screen.

One cold boot of a production SD card with focalized-ui. The opaque rear-screen frame reaches the
pixmap through stock's GPU surface copy (xpp_gl_pixmap_export), so the CPU painter of
lib/xpp-osd-publish/xp4 (damage-limited bands) does not run for it. After a Q RIGHT, a rear dial tick
and a menu DOWN the test records the GPU export record (copies, failures, last EGL error, stage) and the
painter's record (xpp_osd_publish_paint_rows_record: rows of the latest CPU paint, bands, full paints,
partial paints), and asserts each step made GPU copies with no failure and no CPU paint. Results are
written to $XT3_PARTIAL_PAINT_OUT/partial_paint.json (default out/xt3_partial_paint).
"""
import json
import os
import struct
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_PARTIAL_PAINT_OUT', ROOT / 'out' / 'xt3_partial_paint'))
ROOT_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
               'gl_state show_tries open_result shown').split()
SETTLE = 300_000_000

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000), pytest.mark.timeout(3000)]


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-partial-', dir=OUT)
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


def paint(camera):
    rows, bands, full, partial = struct.unpack(
        '<4I', camera.read(camera.mod_address('xpp_osd_publish_paint_rows_record'), 16))
    return dict(rows=rows, bands=bands, full=full, partial=partial)


def press_key(camera, control):
    """Press `control` and wait for the page to take the key (stock's cursor row does not move)."""
    before = root(camera)['key_events']
    camera.press(control, until=lambda: root(camera)['key_events'] != before,
                 description=f'the page to take {control}')


def frame(camera):
    camera.settle(SETTLE)
    return bytes(camera._frame['rgba'])


def export(camera):
    return dict(zip('copies failures last_egl_error last_stage'.split(), struct.unpack(
        '<4I', camera.read(camera.mod_address('xpp_gl_gpu_export_record'), 16))))


def step(camera, action, results, name, problems):
    """Runs action, waits for the screen to settle, and records the export and the painter after it."""
    before, painted_before = export(camera), paint(camera)
    action()
    camera.settle(SETTLE)
    after, painted_after = export(camera), paint(camera)
    results[name] = dict(export_before=before, export_after=after, paint_before=painted_before,
                         paint_after=painted_after, gpu_copies=after['copies'] - before['copies'])
    if after['copies'] <= before['copies'] or after['failures'] != before['failures']:
        problems.append((name, 'GPU export', before, after))
    if painted_after != painted_before:
        problems.append((name, 'the CPU painter ran', painted_before, painted_after))


def test_gpu_steps(camera):
    results, problems = {}, []
    assert camera.mode() == 3, camera.state()
    camera.press('quick', until=lambda: root(camera)['shown'] == 1, description='the Q page to show')
    camera.settle(1_500_000_000)
    step(camera, lambda: press_key(camera, 'right'), results, 'q_right', problems)
    step(camera, lambda: camera.board.turn_dial('rear_command_dial', 1), results, 'dial_tick', problems)
    camera.press('back', until=lambda: root(camera)['active'] == 0, description='the Q page to close')
    camera.settle(1_500_000_000)
    camera.press('menu_ok', until=lambda: root(camera)['shown'] == 1, description='the root page to show')
    camera.settle(1_500_000_000)
    step(camera, lambda: press_key(camera, 'down'), results, 'menu_down', problems)
    results['problems'] = problems
    (OUT / 'partial_paint.json').write_text(json.dumps(results, indent=1))
    assert not problems, problems
