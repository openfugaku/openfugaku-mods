"""Exercise playback network operations through FocalUI."""

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import cold_boot, still_capture_inputs

from .hero import _page_text, _wait_focalized_ui_page
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _select_row
from .raw_conversion import _capture_raw


@still_capture_inputs
@needs_linked('Focalized_networkOperationView')
@walkthrough('Playback Wireless Communication starts with the stock cursor closed',
             role='test', feature='focalized_ui')
def wireless_direct(camera, guide):
    _capture_raw(camera, guide)
    requests = []

    class WirelessRequests(CallTrace):
        def _hit(self, cpu, routine):
            operation = cpu.reg_read(registers.R0)
            if operation == 8:
                requests.append(camera.render_probe()['ui_mode'])

    with _require_stock_cursor_inactive(camera), WirelessRequests(camera, {
        'mode request': camera.symbols['ui_select_next_operation_state'],
    }):
        # Capture before the radio starts. The default X-E2 profile has no SDIO radio.
        with guide.step('Open the FocalUI Playback menu'):
            _press_camera_contact(camera, 'menu')
            page = _wait_focalized_ui_page(camera, 'FocalUI Playback menu',
                                          lambda p: p.depth == 1 and p.item_count > 0, settle=True)
        _select_row(camera, page, 'WIRELESS COMMUNICATION')
        camera.wait_until(lambda: camera.render_probe()['ui_mode'] == 7
                          and camera.focalized_ui_menu.open(camera.board)
                          and camera.focalized_ui_display.owns_display(camera.board),
                          'Fuji’s Wireless Communication mode', seconds=10, track_frames=False)
        assert requests == [camera.catalog.modes['play']], requests
        # The radio can enter its mode while the cached playback list stays
        # on the LCD. Check the panel the user sees as well as the mode.
        _wait_focalized_ui_page(camera, 'Wireless panel replaces the playback list',
                                lambda p: p.item_count == 0 and
                                _page_text(p.title) == 'WIRELESS COMMUNICATION')


@cold_boot
@still_capture_inputs
@needs_linked('Focalized_networkOperationView', 'focalized_exwifi_init_stock')
@walkthrough('PC Auto Save from playback without using Fn', role='test', feature='focalized_ui')
def pc_save_destination(camera, guide):
    camera.prepare_still_capture()
    camera.return_to_shooting()
    _check_pc_save_destination(camera, guide)


@cold_boot
@still_capture_inputs
@needs_linked('Focalized_networkOperationView', 'focalized_exwifi_init_stock')
@walkthrough('PC Auto Save from playback after holding Fn', role='test', feature='focalized_ui')
def pc_save_after_fn(camera, guide):
    camera.prepare_still_capture()
    camera.return_to_shooting()
    # On the X70, consuming timer 16 left 0xa0f held
    # through playback. A fresh boot without this shortcut hid the bug.
    with guide.step('Hold Fn to open assignment, then leave without changing it'):
        camera.hold_until('fn', lambda _: camera.focalized_ui_menu.open(camera.board))
        camera.return_to_shooting()
    _check_pc_save_destination(camera, guide)


def _check_pc_save_destination(camera, guide):
    camera.enter_playback(camera.take_photo())

    # Give the emulator one registered PC. service_buffers.h places the
    # named records after the ready flag, padding and ten router records.
    cache = camera.catalog.stock_symbols()['s4_debug_saved_block']
    first = cache + 8 + 10 * 0x6c
    with guide.step('Load one test destination into the emulated settings cache'):
        camera.board.write_memory(first, b'FUJI-TEST'.ljust(0x26, b'\0'), 0)
        camera.board.write_memory(cache, (1).to_bytes(4, 'little'), 0)

    with _require_stock_cursor_inactive(camera):
        with guide.step('Select PC AUTO SAVE from the Playback menu'):
            _press_camera_contact(camera, 'menu')
            page = _wait_focalized_ui_page(camera, 'Playback menu',
                                          lambda p: p.depth == 1 and p.item_count > 0, settle=True)
            _select_row(camera, page, 'PC AUTO SAVE')
            _wait_focalized_ui_page(camera, 'Registered PC replaces the playback list',
                                    lambda p: _page_text(p.title) == 'SELECT DESTINATION PC' and
                                    _page_text(p.focused_value) == 'FUJI-TEST', settle=True)
        with guide.step('Cancel back to playback'):
            _press_camera_contact(camera, 'back')
            camera.wait_until(lambda: not camera.focalized_ui_menu.open(camera.board) and
                              camera.render_probe()['ui_mode'] == camera.catalog.modes['play'],
                              'Playback without a network panel', seconds=10, track_frames=False)
