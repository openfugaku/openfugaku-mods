"""X-T3 5.11 emulator check that the hidden warm-up starts at idle and the first Q open reuses it.

One cold boot of a production SD card with focalized-ui. After about 15 s of idle in REC the warm-up
record is done with hidden frames built, the hidden GL session is open, and the first Q open waits
for no opening hold.
"""
import json
import os
import struct
import tempfile
from pathlib import Path

import pytest

from emulator.viewer.adc_ladder import AdcLadder

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_WARM_OUT', ROOT / 'out' / 'xt3_warm_open'))
WARM_FIELDS = 'state start_ms end_ms aborts hidden_frames'.split()
OPEN_FIELDS = ('show_ms first_frame_ms request_calls run_calls deferred_runs deferred_requests holds '
               'frames_started output_retries frames flips').split()
ROOT_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
               'gl_state show_tries open_result shown').split()
IDLE_INSTRUCTIONS = 20_000_000_000  # about 15 s at 1.296 M instructions per ms

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000), pytest.mark.timeout(3000)]


def words(camera, symbol, fields):
    data = camera.read(camera.mod_address(symbol), 4 * len(fields))
    return dict(zip(fields, struct.unpack(f'<{len(fields)}I', data)))


def press_q(camera):
    """Q down for the declared hold, then up, without `press`'s wait for a quiet screen."""
    ladder = AdcLadder(camera._adc)
    (channel, level), = ladder.presses('quick', camera.catalog.data['inputs']['bindings']).items()
    camera.board.set_adc_input(channel, level)
    camera.hold_input(ladder.hold_instructions)
    camera.board.set_adc_input(channel, ladder.baseline()[channel])


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-warm-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focalized-ui'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


def test_warm_up_runs_at_idle_and_first_open_is_warm(camera):
    assert camera.mode() == 3, camera.state()
    ran = 0
    while ran < IDLE_INSTRUCTIONS:
        camera._run(500_000_000)
        ran += 500_000_000
        if words(camera, 'Focalized_xt3WarmRecord', WARM_FIELDS)['state'] in (3, 5):
            break
    warm = words(camera, 'Focalized_xt3WarmRecord', WARM_FIELDS)
    root = words(camera, 'Focalized_xt3RootProbe', ROOT_FIELDS)
    result = dict(warm=warm, idle_root=root, gl_state=camera.mod_value('xpp_gl_state_record'))
    assert warm['state'] == 3 and warm['hidden_frames'] > 0, result
    assert result['gl_state'] != 0, result  # the hidden session stays open

    before = root['opens']
    press_q(camera)
    ran = 0
    while ran < 20_000_000_000:
        camera._run(4_000_000)
        ran += 4_000_000
        now = words(camera, 'Focalized_xt3RootProbe', ROOT_FIELDS)
        if now['shown'] == 1 and now['opens'] > before:
            break
    camera.settle(1_000_000_000)
    opened = words(camera, 'xpp_gl_open_record', OPEN_FIELDS)
    result['open'] = opened
    result['root'] = words(camera, 'Focalized_xt3RootProbe', ROOT_FIELDS)
    (OUT / 'warm_open.json').write_text(json.dumps(result, indent=1))
    assert result['root']['opens'] > before, result
    assert opened['holds'] == 0, result
