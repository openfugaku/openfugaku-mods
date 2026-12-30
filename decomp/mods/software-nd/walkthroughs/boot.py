"""Power on with Software ND: stock REC initialization finishes.

Software ND reads its preference from FUJIMOD/SETTINGS.JSN at boot. With the
FujiMod boot pump (lib/cardio pace.c) that read ran 5 ms after the UI mode
became shooting, while stock's REC initialization (UI machine 24) was still in
state 5 with the UI busy flag set; it stayed there for good and the camera never
reached idle REC. The pump now waits for REC initialization to finish.
"""
import json
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

PATH = 'FUJIMOD/SETTINGS.JSN'
# UI_STATES[24] (record_transition_state + 0x30, halfword) and the UI busy flag
# (frame_policy.field_edc8), as the walkthrough's idle-REC check reads them.
REC_INIT_STATE, UI_BUSY = 0x15e4eec, 0xcbf3a0
ND8 = 3  # software_nd_control.strength: the card's 'nd8' minus one
PACE_STOPPED, PACE_DONE = 2, 1


def rec_idle(camera):
    return camera.word(REC_INIT_STATE) & 0xffff == 0 and camera.word(UI_BUSY) == 0


def pace(camera):
    raw = camera.board.read_memory(camera.symbols['FM_cardioPaceStatus'], 36, 0)
    return dict(zip(('state', 'reason', 'start_error', 'periods', 'active_periods', 'steps',
                     'waits_mode', 'waits_busy', 'waits_stock'), struct.unpack('<3i6I', raw)))


def assert_booted(camera, guide):
    with guide.step('Reach idle REC and load the saved ND8 strength from the card'):
        assert rec_idle(camera), (hex(camera.word(REC_INIT_STATE)), camera.word(UI_BUSY))
        camera.wait_until(lambda: camera.word(camera.symbols['software_nd_settings'] + 52) > 0,
                          'Software ND preferences load', seconds=5)
        assert camera.word(camera.symbols['software_nd_control'] + 4) == ND8
        assert camera.word('software_nd_control') == 0
        if 'FM_cardioPaceStatus' in camera.symbols:
            camera.wait_until(lambda: pace(camera)['state'] == PACE_STOPPED, 'boot pump finished', seconds=5)
            assert pace(camera)['reason'] == PACE_DONE, pace(camera)
            guide.report.setdefault('pace', []).append(pace(camera))


@card_files({PATH: json.dumps({'software_nd': {'selected': False, 'strength': 'nd8'}}).encode()})
@walkthrough('Power on with Software ND and a saved preference: REC becomes idle', role='test')
def power_on(camera, guide):
    assert_booted(camera, guide)
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    assert_booted(camera, guide)
