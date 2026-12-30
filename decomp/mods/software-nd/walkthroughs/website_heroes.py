"""Every native choice, with real saved JPEGs at the exposure extremes."""
from tools.walkthroughs.card_json import card_json

from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, assert_playback
from tools.walkthroughs.photos import keep_photo

from . import controls

OPTION_ORDER = (1, 2, 3, 4, 5, 0)
PHOTOGRAPHS = (1, 5)
DIMENSIONS = (4896, 3264)
STRENGTHS = ('auto', 'nd2', 'nd4', 'nd8', 'nd16')


def _saved(camera, index):
    address = camera.symbols['software_nd_settings']
    requested = camera.word(address + 92)
    assert requested > 0
    # The illustrated shot is already captured. Only the settings generation
    # and SD card completion can satisfy the remaining assertions.
    camera.wait_until(lambda: camera.word(address + 96) >= requested,
                      'Software ND preference save', seconds=10, track_frames=False)
    sd = CardFiles.for_board(camera.board)
    camera.wait_until(lambda: not sd.state()['busy'], 'SD preference write completion',
                      track_frames=False)
    value = card_json(sd.read('FUJIMOD/SETTINGS.JSN', max_bytes=16384))['software_nd']
    assert value.get('selected', False) == bool(index), value
    # OFF retains ND16, the last active strength in OPTION_ORDER. The settings
    # writer omits fields equal to their default, and AUTO is the default.
    assert value.get('strength', 'auto') == (STRENGTHS[index - 1] if index else 'nd16'), value


def _verify_choice(camera, guide, index):
    camera.return_to_shooting()
    controls.settled(camera)
    base = camera.symbols['software_nd_control']
    with guide.step('View ' + controls.LABELS[index] + ' in shooting mode'):
        # AUTO meters a strength at half-press; the fixed ones only report
        # their chosen strength.
        assert camera.word('software_nd') == 0
        assert camera.word(camera.symbols['FM_BurstStack_observation'] + 44) == 0
        if index == 1:
            camera.half_press_shutter()
        assert camera.word(base) == camera.word('software_nd_user_selected') == bool(index)
        assert camera.word('software_nd_menu_status') == 0
        assert camera.word(camera.symbols['ui_input_settings'] + 0xb0) == 28
        if index:
            assert camera.word(base + 4) == index - 1
            camera.wait_until(lambda: 0 < camera.word('FM_StockDisplay_sequenceStatus') <= 24,
                              'native Software ND strength text')
    if index in PHOTOGRAPHS:
        _photograph(camera, guide, index)
    _saved(camera, index)


def _photograph(camera, guide, index):
    with guide.step('Press the shutter to save one ' + controls.LABELS[index] + ' photograph'):
        photo = camera.take_photo()
        assert tuple(photo['dimensions']) == DIMENSIONS, photo
        assert len(photo['photos']) == 1
        if index:
            sequence = camera.symbols['software_nd_sequence']
            camera.wait_until(lambda: camera.word(sequence) == 6,
                              'aligned capture completed', seconds=20)
            assert camera.word(sequence + 4) == 1000
            assert camera.word(sequence + 8) > 0
            assert camera.word('software_nd') == 0
            assert camera.word(camera.symbols['FM_BurstStack_observation'] + 44) == 0
        else:
            assert camera.word('software_nd') == 0
    keep_photo(camera, photo, controls.LABELS[index])
    # One playback sequence proves the JPEG pipeline; the other photograph
    # is checked through its saved file and native capture state.
    if index == 5:
        with guide.step('Press PLAY to view the saved photograph'):
            playback = camera.enter_playback(photo)
            assert playback['path'] == photo['path']
            assert tuple(playback['dimensions']) == DIMENSIONS
        assert_playback(camera, photo, DIMENSIONS)
        with guide.step('Press DISP/BACK to show photo information'):
            information = camera.show_photo_information()
            assert information['info_display'] is True
            assert information['info_screen'] in ('UILIB_SUB_SCR_PLAYINFO', 'UILIB_SUB_SCR_PLAYINFO2')
            assert information['path'] == photo['path']
            assert tuple(information['dimensions']) == DIMENSIONS
        assert_playback(camera, photo, DIMENSIONS)
        camera.half_press_shutter()
        camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Software ND: every strength, with AUTO and ND16 saving real photographs',
             start_from=controls.ready, feature='software_nd', role='hero',
             hero=ref(menu=controls.ITEM))
def software_nd(camera, guide):
    # Apply all choices through the Focalized SHOOTING MENU row.
    for index in OPTION_ORDER:
        apply_menu_choice(camera, guide, controls.ITEM, index, controls.LABELS[index])
        camera.verify_option(controls.ITEM, index,
                             lambda camera, guide: _verify_choice(camera, guide, index))
