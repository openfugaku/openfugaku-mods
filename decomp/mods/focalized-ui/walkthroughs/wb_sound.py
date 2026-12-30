"""Count operation sounds after the record task finishes a live WB change."""
import json
from pathlib import Path

from emulator.viewer.shutter import TICKS_PER_SECOND
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.target import firmware_id

from .hero import _setting_value
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .submenu_types import CWB_SCENE, WHITE_BALANCE, _shift_values


_facts = Path(__file__).resolve().parents[1] / 'target-facts' / f'{firmware_id()}.json'
_declared = json.loads(_facts.read_bytes())['facts'] if _facts.is_file() else {}
if 'focalized_ui_live_beep_call' in _declared:
    @walkthrough('One operation sound per WHITE BALANCE input', role='test', feature='focalized_ui')
    def white_balance_sound(camera, guide):
        wb = camera.setting_name('UI_SETP_WB')
        axes = [camera.setting_name('UI_SETP_WB_TUNING_' + axis) for axis in ('R', 'B')]

        def shift():
            return tuple(9 - _setting_value(camera, axis) for axis in axes)

        def press(key, label):
            trace.label(label)
            _press_camera_contact(camera, key)
            # BACK can issue two asynchronous changes, one per restored axis.
            until = camera.board.virtual_ticks + TICKS_PER_SECOND // 2
            camera.wait_until(lambda: camera.board.virtual_ticks >= until, 'WB completion sounds',
                              until_tick=until, track_frames=False)
            assert camera.focalized_ui_display.owns_display(camera.board)
            assert sum(trace.calls[label]['sound'].values()) == 1, trace.report()

        direct_wb = 'Focalized_customWbView' in camera.symbols
        with _require_stock_cursor_inactive(camera, direct_wb=direct_wb):
            camera.open_menu_item(WHITE_BALANCE)
            keys = [row['value'] for row in camera.menu()['raw_items']]
            assert _setting_value(camera, wb) == keys[0] == 0
            with CallTrace(camera, {'sound': camera.symbols['beep_submit_1501']}) as trace:
                with guide.step('Preview CUSTOM and return to AUTO'):
                    press('down', 'next preset')
                    assert _setting_value(camera, wb) == keys[1]
                    if direct_wb:
                        press('ok', 'open measurement')
                        assert camera.render_probe()['current_page'] == CWB_SCENE
                        press('back', 'leave measurement')
                        assert camera.menu()['screen_kind'] == 'live_picker'
                    press('up', 'AUTO')
                    assert _setting_value(camera, wb) == 0
                with guide.step('Change Kelvin and return to the WHITE BALANCE wheel'):
                    press('down', 'CUSTOM')
                    press('down', 'color temperature')
                    assert _setting_value(camera, wb) == keys[2]
                    press('ok', 'open Kelvin')
                    kelvin = camera.setting_name('UI_SETP_WB_KELVIN')
                    original = _setting_value(camera, kelvin)
                    press('up', 'change Kelvin')
                    assert _setting_value(camera, kelvin) != original
                    press('down', 'restore Kelvin')
                    assert _setting_value(camera, kelvin) == original
                    press('back', 'leave Kelvin')
                    # Stock keeps COLOR TEMPERATURE on BACK. Move through
                    # CUSTOM to AUTO before the two-axis shift check.
                    assert camera.menu()['screen_kind'] == 'live_picker'
                    assert _setting_value(camera, wb) == keys[2] == 3
                    assert _setting_value(camera, kelvin) == original
                    press('up', 'CUSTOM after Kelvin')
                    assert _setting_value(camera, wb) == keys[1]
                    press('up', 'AUTO before WB SHIFT')
                    assert _setting_value(camera, wb) == 0
                with guide.step('Adjust both axes and cancel both changes'):
                    press('right', 'open grid')
                    assert _shift_values(camera) == (0, 0)
                    press('up', 'blue')
                    assert _shift_values(camera) == (0, 1)
                    press('right', 'red')
                    assert _shift_values(camera) == (1, 1)
                    press('back', 'restore both axes')
                    assert camera.menu()['screen_kind'] == 'live_picker'
                    assert shift() == (0, 0)
                with guide.step('Save a shift'):
                    press('right', 'reopen grid')
                    press('right', 'red again')
                    press('ok', 'save')
                    assert camera.menu()['screen_kind'] == 'list'
                    assert shift() == (1, 0)

        if direct_wb:
            # Switching to SET-UP changes stock's mode directly on every
            # body. Check the first measurement after returning to shooting.
            from tools.bringup.reference_inputs import firmware_document
            from .menu_walk import _press_focalized_ui, SHOOTING_TABS
            with guide.step('Return to WHITE BALANCE after visiting SET-UP'):
                page = _press_focalized_ui(camera, 'left', 'Tab rail', settle=True)
                start = page.tab
                assert 0 <= start < SHOOTING_TABS
                for _ in range(SHOOTING_TABS - start):
                    page = _press_focalized_ui(camera, 'down', 'SET-UP tab', settle=True)
                assert page.tab == SHOOTING_TABS
                for _ in range(SHOOTING_TABS - start):
                    page = _press_focalized_ui(camera, 'up', 'Shooting tab', settle=True)
                assert page.tab == start
                _press_focalized_ui(camera, 'right', 'White Balance row', settle=True)
                _press_focalized_ui(camera, 'ok', 'White Balance picker', settle=True)
            with CallTrace(camera, {'sound': camera.symbols['beep_submit_1501']}) as trace:
                with guide.step('Measure CUSTOM once after SET-UP'):
                    press('down', 'CUSTOM after SET-UP')
                    assert _setting_value(camera, wb) == 1
                    press('ok', 'measure after SET-UP')
                    assert camera.render_probe()['current_page'] == CWB_SCENE
                    menu = firmware_document(camera.catalog.entry)['facts']['remote_menu']['value']
                    assert not camera.word(menu['menu_active_address'])
                    press('back', 'leave after SET-UP')
                    assert camera.menu()['screen_kind'] == 'live_picker'
