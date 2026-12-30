"""Stock setting publication around GL choice and field transactions."""
from tools.walkthroughs.card_json import card_json
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_firmware_path

from .confirmations import _observe
from .hero import IMAGE_QUALITY, TIME_DIFFERENCE_EDITOR


COLOR_SPACE = ref(menu='ui_setup_menu_node', key=0x65)


def _ancillary(camera):
    """Settings stock republishes with every REC setting write."""
    return {camera.setting_name('UI_SETP_' + name) for name in (
        'DIGIZOOM_POS', 'FNUMBER_STEP_A', 'FNUMBER_STEP_M', 'KEEP_OPTZOOM_POS_M', 'KEEP_OPTZOOM_POS_A')}


def _final(calls):
    return {call[0]: call[1] for call in calls}


def _parity_observer(camera):
    import json
    from emulator.viewer.x70_110.menu_parity import X70MenuParity
    from tools.firmware_registry import path

    facts = card_json(path(camera.inventory.camera_catalog.entry, 'menu_parity').read_text())
    return X70MenuParity(camera, facts)


def _assert_left_for(camera, row):
    camera.wait_until(lambda: camera.menu_is_open() and camera.menu().get('screen_kind') == 'list'
                      and camera.menu()['selected_item']['value'] == row,
                      'the list with the row that opened the page', seconds=15,
                      track_frames=False)


@walkthrough('IMAGE QUALITY publishes every stock choice', role='test')
def quality(camera, guide):
    writes = _observe(camera, 'ui_profile_setting_write')
    for value in range(5):
        before = len(writes)
        camera.open_menu_item(IMAGE_QUALITY)
        camera.select_menu_item(ref(menu=1, key=value, via=IMAGE_QUALITY))
        camera.press('ok', navigation=True)
        with guide.step('Apply IMAGE QUALITY ' + str(value)):
            final = _final(writes[before:])
            assert final[camera.setting_name('UI_SETP_QUALITY')] == value, final
            assert _ancillary(camera) <= final.keys(), final
        camera.return_to_shooting()


@needs_firmware_path('menu_parity')
@walkthrough('IMAGE QUALITY rocker previews complete stock publication', role='test')
def quality_rocker(camera, guide):
    observer = _parity_observer(camera)
    writes = _observe(camera, 'ui_profile_setting_write')
    camera.open_menu_item(IMAGE_QUALITY)
    camera.select_menu_item(ref(menu=1, key=0, via=IMAGE_QUALITY))
    camera.press('ok', navigation=True)
    camera.open_menu_item(IMAGE_QUALITY)
    observer.settle()
    for steps in (-1, 1):
        before = len(writes)
        camera.dial(steps)
        observer.settle()
        with guide.step('IMAGE QUALITY rocker ' + str(steps)):
            final = _final(writes[before:])
            assert {camera.setting_name('UI_SETP_QUALITY'), *_ancillary(camera)} <= final.keys(), final
    camera.press('ok', navigation=True)
    camera.return_to_shooting()


@needs_firmware_path('menu_parity')
@walkthrough('INTERVAL TIMER cancellation and compensation publish stock cleanup', role='test')
def interval_cleanup(camera, guide):
    observer = _parity_observer(camera)
    writes = _observe(camera, 'ui_profile_setting_write')
    camera.open_menu_item(ref(menu=0x32))
    for position, expected in (('1/3', 10), ('-1/3', 8)):
        before = len(writes)
        observer.perform({'kind': 'position', 'control': 'exposure_compensation_dial',
                          'position': position})
        with guide.step('Interval exposure compensation ' + position):
            final = _final(writes[before:])
            assert final[camera.setting_name('UI_SETP_EXPOSURE')] == expected, final
            assert _ancillary(camera) <= final.keys(), final
    before = len(writes)
    observer.perform({'kind': 'key', 'name': 'back'})
    with guide.step('Cancel INTERVAL TIMER'):
        final = _final(writes[before:])
        assert {camera.setting_name('UI_SETP_DIGIZOOM_STATUS'), *_ancillary(camera)} <= final.keys(), final
    camera.return_to_shooting()


@walkthrough('TIME DIFFERENCE entry applies LOCAL and its sign', role='test')
def time_difference_entry(camera, guide):
    writes = _observe(camera, 'ui_profile_setting_write')
    camera.open_menu_item(TIME_DIFFERENCE_EDITOR)
    with guide.step('Enter TIME DIFFERENCE'):
        final = _final(writes)
        expected = {camera.setting_name('UI_SETP_WORLDSELECT'): 1, camera.setting_name('UI_SETP_GPS_TIME_DEAL'): 2,
                    camera.setting_name('UI_SETP_WORLDSIGN'): 0}
        assert {setting: final.get(setting) for setting in expected} == expected, final
    camera.return_to_shooting()
    before = len(writes)
    camera.open_menu_item(ref(menu=0x49, key=0, via=ref(menu='ui_setup_menu_node', key=0x98)))
    with guide.step('Apply HOME'):
        final = _final(writes[before:])
        assert final.get(camera.setting_name('UI_SETP_WORLDSELECT')) == 0, final
        # Stock leaves the page for SET-UP's TIME DIFFERENCE row.
        _assert_left_for(camera, 0x98)
    camera.return_to_shooting()


@walkthrough('Commit STANDARD and DIGITAL SPLIT IMAGE in MF ASSIST', role='test')
def mf_assist(camera, guide):
    with guide.step('Select manual focus'):
        camera.set_focus_mode('mf')
    writes = _observe(camera, 'ui_profile_setting_write')
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    parent = ref(menu='ui_shooting_menu_node', key=0x82)
    for value in (1, 0):
        before = len(writes)
        camera.open_menu_item(ref(menu=0x1f, key=value, via=parent))
        with guide.step('Apply DIGITAL SPLIT IMAGE' if value else 'Apply STANDARD'):
            final = _final(writes[before:])
            assert final.get(camera.setting_name('UI_SETP_MF_ASSIST')) == value, final
            # Stock closes MF ASSIST on the choice.
            _assert_left_for(camera, 0x82)
        camera.return_to_shooting()
    assert not handoffs, handoffs


@walkthrough('COLOR SPACE choice refreshes the record settings SET-UP would', role='test')
def color_space_refresh(camera, guide):
    from tools.walkthroughs import stock_settings
    from .hero import _setting_value
    derived = camera.symbols['ui_input_settings'] + stock_settings.offset(camera, 'color_space')
    setting = camera.setting_name('UI_SETP_COLOR_SPACE')
    before = _setting_value(camera, setting)
    target = 0 if before == 1 else 1
    assert camera.word(derived) == before, (camera.word(derived), before)
    camera.open_menu_item(COLOR_SPACE)
    camera.select_menu_item(ref(menu=73, key=target, via=COLOR_SPACE))
    camera.press('ok', navigation=True)
    # Only ui_apply_record_mode_settings applies the color space. The X70
    # runs it after each SET-UP accept; the X-E2S runs it on the return to
    # shooting (its applier 0x9078d4 has that one caller).
    camera.return_to_shooting()
    with guide.step('Apply COLOR SPACE ' + str(target)):
        camera.wait_until(lambda: camera.word(derived) == target,
                          'the refreshed color space', seconds=5, track_frames=False)
        assert _setting_value(camera, setting) == target


@needs_firmware_path('menu_parity')
@walkthrough('Stock exposure dials close GL choices and field pages', role='test')
def control_exits(camera, guide):
    observer = _parity_observer(camera)
    for target, title in ((IMAGE_QUALITY, 'IMAGE QUALITY'),
                          (ref(menu=0x32), 'INTERVAL TIMER')):
        for control, position in (('shutter_speed_dial', '4000'),
                                  ('aperture_ring', '2.8')):
            positions = camera.control_positions(control)
            initial = next(row['id'] for row in positions if row['id'] != position)
            observer.perform({'kind': 'position', 'control': control, 'position': initial})
            camera.open_menu_item(target)
            observer.settle()
            observer.perform({'kind': 'position', 'control': control, 'position': position})
            with guide.step(title + ' closes on ' + control):
                assert not observer.menu_open()
                assert camera.focalized_ui_menu.closed(camera.board)
