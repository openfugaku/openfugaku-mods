"""Exercise the RAW controller while FocalUI owns playback."""

from struct import unpack

from emulator.testbed.guest_calls import guest_call
from emulator.viewer.camera import Camera
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import saved_photos

from .hero import _page_text, _wait_focalized_ui_page
from tools.focalized_ui.model import FOCUS_SCOPE_ROWS
from .pc_save import (_open_child, _press_camera_contact, _require_stock_cursor_inactive,
                      _select_row)


def _choose_option(camera, label):
    page = _wait_focalized_ui_page(camera, label, lambda current: current.popup_open)
    for _ in range(page.popup_count):
        if _page_text(page.popup_focused_label.utf8) == label:
            _press_camera_contact(camera, 'ok')
            return _wait_focalized_ui_page(camera, f'{label} applied',
                                           lambda current: not current.popup_open)
        previous = page.popup_focused
        _press_camera_contact(camera, 'down')
        page = _wait_focalized_ui_page(camera, f'next option toward {label}',
                                      lambda current: current.popup_focused != previous)
    raise AssertionError(f'{label} was not offered')


def _prepare_lensless_still_capture(camera, page):
    page = _open_child(camera, page, 'MORE SHOOTING OPTIONS')
    _select_row(camera, page, 'SHOOT WITHOUT LENS')
    _choose_option(camera, 'ON')
    _press_camera_contact(camera, 'back')
    _wait_focalized_ui_page(camera, 'Shooting menu', lambda current: current.depth == 1)
    _press_camera_contact(camera, 'back')
    Camera.prepare_still_capture(camera)


def _capture_raw(camera, guide, *, count=1, enter_playback=True):
    if camera.catalog.entry['id'] == 'x70-110':
        choose_quality(camera, guide, *RAW_QUALITIES[0])
        camera.prepare_still_capture()
    else:
        _press_camera_contact(camera, 'menu')
        page = _wait_focalized_ui_page(camera, 'Shooting menu', lambda current:
                                       current.depth == 1 and current.focus == FOCUS_SCOPE_ROWS)
        _select_row(camera, page, 'IMAGE QUALITY')
        page = _choose_option(camera, 'FINE+RAW')
        _prepare_lensless_still_capture(camera, page)
    camera.return_to_shooting()
    for _ in range(count):
        photo = camera.take_photo()
        path = photo['path'][:-4] + '.RAF'
        assert camera.card_file(path).startswith(b'FUJIFILMCCD-RAW '), path
    if enter_playback:
        camera.enter_playback(photo)


@still_capture_inputs
@needs_linked('x70_menu_style_focalized_only', 'x70_menu_driver_press')
@walkthrough('RAW controller previews, cancels and saves with the cursor closed',
             role='test', feature='focalized_ui')
def held_playback(camera, guide):
    _capture_raw(camera, guide)
    assert not camera.menu_is_open()
    settings_scene = {'x70-110': 374, 'xe2-411': 372}[camera.catalog.entry['id']]
    before = set(saved_photos(camera.board, strict=True))
    hold = camera.symbols['native_playback_held']
    saved_hold = camera.board.read_memory(hold, 4, 0)
    camera.board.write_memory(hold, (1).to_bytes(4, 'little'), 0)

    def driver_press(key):
        # The Film Editor submits these through lib/menu-driver. Physical Q
        # belongs to the camera's own FocalUI shortcut instead.
        code = {'ok': 0, 'back': 5, 'q': 7}[key]
        assert guest_call(camera.board, camera.symbols['x70_menu_driver_press'], code, 0) == 1

    def request_scene(key, scene, title):
        with guide.step(title):
            driver_press(key)
            camera.wait_until(lambda: camera.render_probe()['current_page'] == scene,
                              title, seconds=30, track_frames=False)
            assert not camera.menu_is_open()

    try:
        with _require_stock_cursor_inactive(camera):
            request_scene('q', settings_scene, 'Initialize the RAW settings')
            request_scene('q', settings_scene + 1, 'Preview the developed RAW')
            request_scene('back', settings_scene, 'Cancel the preview')
            assert set(saved_photos(camera.board, strict=True)) == before
            request_scene('q', settings_scene + 1, 'Preview the RAW again')
            with guide.step('Save a JPEG'):
                driver_press('ok')
                camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                                  'one developed JPEG on the SD card', seconds=30, track_frames=False)
                path, = set(saved_photos(camera.board, strict=True)) - before
                assert camera.card_file(path).startswith(b'\xff\xd8'), path
                assert not camera.menu_is_open()
    finally:
        camera.board.write_memory(hold, saved_hold, 0)


@still_capture_inputs
@needs_linked('x70_menu_style_focalized_only')
@walkthrough('Playback RAW Conversion and Q open FocalUI without a stock cursor',
             role='test', feature='focalized_ui')
def focal_conversion(camera, guide):
    _capture_raw(camera, guide)
    settings_scene, edits = {
        'x70-110': (374, 0x00cc4ca0),
        'xe2-411': (372, 0x00cdc074),
    }[camera.catalog.entry['id']]
    raw_white_balance, raw_sharpness = edits + 0xc, edits + 0x20
    before = set(saved_photos(camera.board, strict=True))

    def wait_settings(*, settle=False):
        return _wait_focalized_ui_page(camera, 'FocalUI RAW settings', lambda page:
            page.item_count > 0 and not page.popup_open and _page_text(page.title) == 'RAW CONVERSION'
            and camera.render_probe()['current_page'] == settings_scene, settle=settle)

    def select_key(page, key):
        for _ in range(page.item_count):
            if camera.menu()['selected_item']['value'] == key:
                _press_camera_contact(camera, 'ok')
                return
            previous = page.focused
            _press_camera_contact(camera, 'down')
            depth = page.depth
            page = _wait_focalized_ui_page(camera, 'the next RAW choice',
                lambda view: view.depth == depth and view.focused != previous)
        raise AssertionError(f'RAW choice {key} was not offered')

    def white_balance():
        _select_row(camera, wait_settings(), 'WHITE BALANCE')
        return _wait_focalized_ui_page(camera, 'RAW White Balance', lambda page:
            page.depth == settings.depth + 1 and _page_text(page.title) == 'WHITE BALANCE')

    def select_option(page, key):
        for _ in range(page.popup_count):
            observed = camera.focalized_ui_menu.observed(camera.board)
            if observed.option_keys[page.popup_focused] == key:
                _press_camera_contact(camera, 'ok')
                return
            previous = page.popup_focused
            _press_camera_contact(camera, 'down')
            page = _wait_focalized_ui_page(camera, 'the next RAW option', lambda view:
                view.popup_open and view.popup_focused != previous)
        raise AssertionError(f'RAW option {key} was not offered')

    def shift_values():
        return unpack('<2i', camera.board.read_memory(edits + 0x14, 8, 0))

    def open_shift():
        select_key(wait_settings(), 4)
        _wait_focalized_ui_page(camera, 'the RAW White Balance Shift grid',
                               lambda page: page.depth == settings.depth + 1 and page.editor_open)

    def preview():
        _press_camera_contact(camera, 'q')
        camera.wait_until(lambda: camera.render_probe()['current_page'] == settings_scene + 1,
                          'RAW preview', seconds=20, track_frames=False)
        _wait_focalized_ui_page(camera, 'FocalUI preview controls', lambda page:
            page.item_count == 0 and _page_text(page.title) == 'RAW CONVERSION', settle=True)

    assert not camera.menu_is_open()
    with _require_stock_cursor_inactive(camera):
        with guide.step('Open RAW Conversion from Playback'):
            _press_camera_contact(camera, 'menu')
            root = _wait_focalized_ui_page(camera, 'Playback menu', lambda page: page.depth == 1)
            _select_row(camera, root, 'RAW CONVERSION')
            settings = wait_settings()
        opening_colors = camera.board.read_memory(edits + 0xc, 16, 0)
        with guide.step('Apply a RAW white balance preset'):
            assert camera.word(raw_white_balance) != 10
            select_key(white_balance(), 9)
            camera.wait_until(lambda: camera.word(raw_white_balance) == 10,
                              'the preset in the native RAW edit buffer', seconds=10, track_frames=False)
            settings = wait_settings(settle=True)
            assert _page_text(settings.focused_label.utf8) == 'WHITE BALANCE'
        with guide.step('Choose 9100 K for RAW conversion'):
            select_key(white_balance(), 8)
            kelvin = _wait_focalized_ui_page(camera, 'the RAW Kelvin choices',
                lambda page: page.popup_open and page.popup_count == 31)
            select_option(kelvin, 1)
            camera.wait_until(lambda: camera.word(raw_white_balance) == 15
                              and (camera.word(edits + 0x10) & 0xffff) == 9100,
                              'Kelvin in the native RAW edit buffer', seconds=10, track_frames=False)
            settings = wait_settings(settle=True)
            assert _page_text(settings.focused_label.utf8) == 'WHITE BALANCE'
        with guide.step('Restore the captured white balance'):
            select_key(settings, 12)
            camera.wait_until(lambda: camera.board.read_memory(edits + 0xc, 16, 0) == opening_colors,
                              'the captured white balance', seconds=10, track_frames=False)
            settings = wait_settings()
        with guide.step('Preview a shift and cancel both axes'):
            opening_shift = shift_values()
            open_shift()
            _press_camera_contact(camera, 'right')
            _press_camera_contact(camera, 'up')
            camera.wait_until(lambda: shift_values() == tuple(value + 20 for value in opening_shift),
                              'both previewed RAW shift values', seconds=10, track_frames=False)
            _press_camera_contact(camera, 'back')
            settings = wait_settings()
            assert shift_values() == opening_shift
        with guide.step('Apply both White Balance Shift axes'):
            open_shift()
            _press_camera_contact(camera, 'left')
            _press_camera_contact(camera, 'down')
            _press_camera_contact(camera, 'ok')
            settings = wait_settings()
            assert shift_values() == tuple(value - 20 for value in opening_shift)
        with guide.step('Change the conversion sharpness'):
            original_sharpness = camera.word(raw_sharpness)
            _select_row(camera, settings, 'SHARPNESS')
            picker = _wait_focalized_ui_page(camera, 'RAW sharpness options',
                                             lambda page: page.popup_open)
            move = 'up' if picker.popup_focused + 1 == picker.popup_count else 'down'
            _press_camera_contact(camera, move)
            _wait_focalized_ui_page(camera, 'a different RAW sharpness', lambda page:
                page.popup_focused != picker.popup_focused)
            _press_camera_contact(camera, 'ok')
            camera.wait_until(lambda: camera.word(raw_sharpness) != original_sharpness,
                              'updated native RAW sharpness', seconds=10, track_frames=False)
            wait_settings(settle=True)
        with guide.step('Preview the conversion'):
            preview()
        with guide.step('Back returns to the RAW settings'):
            _press_camera_contact(camera, 'back')
            wait_settings()
            assert set(saved_photos(camera.board, strict=True)) == before
        with guide.step('Return to the Playback display'):
            _press_camera_contact(camera, 'back')
            _wait_focalized_ui_page(camera, 'Playback menu', lambda page: page.depth == 1)
            _press_camera_contact(camera, 'back')
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                              'Playback display', seconds=10, track_frames=False)
        with guide.step('Open the same RAW settings using Q'):
            _press_camera_contact(camera, 'q')
            wait_settings()
        with guide.step('Preview from the Q shortcut'):
            preview()
        with guide.step('Save a JPEG'):
            _press_camera_contact(camera, 'ok')
            camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                              'converted JPEG', seconds=30, track_frames=False)
            path, = set(saved_photos(camera.board, strict=True)) - before
            assert camera.card_file(path).startswith(b'\xff\xd8'), path
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                              'Playback display after saving', seconds=10, track_frames=False)
            assert not camera.menu_is_open()
