"""Resolved Q shutter settings remain authoritative with a reassigned dial.

Assignments load from the card fixture; shutter values and film changes use
native Q controls and the physical dial throughout the rehearsal.
"""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.quick import _dial_to
from emulator.testbed.guest_calls import guest_call
from .controls import settled
from .drive import open_nd

SHUTTER = 'qfn_stock_shutter_speed'
CARD = {'FUJIMOD/SETTINGS.JSN': json.dumps({
    'controls': {'dial': {'version': 3, 'shutter_speed_dial': {
        'action': 'film_simulation', 'positions': ['0', '3', '1']}},
        'quick_menu': {'8': 'shutter_speed'}},
    'software_nd': {'selected': False, 'strength': 'nd4'},
}).encode()}


def choose_nd(camera, value):
    open_nd(camera)
    for _ in range(5):
        if camera.menu()['selected_item']['value'] == value:
            break
        camera.press('right')
    assert camera.menu()['selected_item']['value'] == value
    camera.press('menu')
    settled(camera)


def open_shutter(camera):
    camera.press('q')
    camera.select_q_tile(2, 4)
    assert camera.q_assignment(7) == SHUTTER


def close_shutter(camera):
    camera.press('menu')
    camera.wait_until(lambda: camera.render_probe()['current_page'] in
        (0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e) and
        camera.render_probe()['ui_idle'], 'Q shutter return to shooting')


@card_files(CARD)
@still_capture_inputs
@walkthrough('Set shutter speed through Q with a reassigned shutter dial')
def ready(camera, guide):
    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    base = camera.symbols['ui_input_settings']
    with guide.step('Select one second through Q'):
        open_shutter(camera)
        _dial_to(camera, SHUTTER, 2)
        close_shutter(camera)
        camera.wait_until(lambda: camera.word(base + 0xb0) == 28, 'Q one-second shutter')
    for position, film in (('1', 1), ('T', 3)):
        with guide.step('Select film simulation with shutter dial ' + position):
            camera.set_control_position('shutter_speed_dial', position,
                lambda film=film: camera.word(base + 0x8c) == film)
            assert camera.word(base + 0xb0) == 28
    with guide.step('Q retains the one-second shutter'):
        open_shutter(camera)
        assert camera.q_preview(SHUTTER) == 2
        close_shutter(camera)
        assert camera.word(base + 0xb0) == 28
        assert camera.word(base) == 0x22


@card_files(CARD)
@still_capture_inputs
@walkthrough('Capture Software ND using the Q shutter with a reassigned dial', start_from=ready)
def capture(camera, guide):
    with guide.step('Select Software ND4 in DRIVE'):
        choose_nd(camera, 3)
        assert camera.control_position('shutter_speed_dial') == 'T'
        assert camera.word(camera.symbols['ui_input_settings'] + 0xb0) == 28
    with guide.step('Save the one-second Software ND photograph'):
        photo = camera.take_photo()
        sequence = camera.symbols['software_nd_sequence']
        camera.wait_until(lambda: camera.word(sequence) == 6, 'Q-shutter ND completion', seconds=12)
        assert camera.word(sequence + 4) == 1000
        assert camera.word(sequence + 8) > 0
        assert len(photo['photos']) == 1
        assert tuple(photo['dimensions']) == (4896, 3264)
        assert camera.word(camera.symbols['FM_BurstStack_observation'] + 44) == 0
        assert guest_call(camera.board, camera.symbols['x70_record_frame_sink_pending']) == 0
        guide.report['q_shutter_photo'] = photo
