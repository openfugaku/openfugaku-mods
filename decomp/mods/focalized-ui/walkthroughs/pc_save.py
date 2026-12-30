"""Exercise the PC Auto Save menu through the camera's selector and keys."""

from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.model import FOCUS_SCOPE_ROWS, FOCUS_SCOPE_TABS
from tools.walkthroughs.applicability import needs_capability, needs_linked
from tools.walkthroughs.call_trace import CallTrace

from .hero import _page_text, _wait_focalized_ui_page
from .menu_walk import SHOOTING_TABS, _press_camera_contact, _require_stock_cursor_inactive


def _select_row(camera, page, name):
    for _ in range(page.item_count):
        if _page_text(page.focused_label.utf8) == name:
            _press_camera_contact(camera, 'ok')
            return
        previous = page.focused
        _press_camera_contact(camera, 'down')
        page = _wait_focalized_ui_page(camera, 'the next menu row',
                                      lambda current: current.focused != previous)
    raise AssertionError(f'{name} was not offered')


def _open_child(camera, page, name):
    _select_row(camera, page, name)
    return _wait_focalized_ui_page(camera, name, lambda current: current.depth > page.depth)


def _setup_rows(camera):
    _press_camera_contact(camera, 'menu')
    _wait_focalized_ui_page(camera, 'the Shooting menu', lambda p: p.depth == 1)
    _press_camera_contact(camera, 'left')
    _wait_focalized_ui_page(camera, 'the tab rail', lambda p: p.focus == FOCUS_SCOPE_TABS)
    for tab in range(1, SHOOTING_TABS + 1):
        _press_camera_contact(camera, 'down')
        _wait_focalized_ui_page(camera, f'tab {tab + 1}', lambda p: p.tab == tab)
    _press_camera_contact(camera, 'right')
    return _wait_focalized_ui_page(camera, 'Set-Up rows', lambda p: p.focus == FOCUS_SCOPE_ROWS)


def _connection_settings(camera):
    return _open_child(camera, _setup_rows(camera), 'CONNECTION SETTING')


@needs_linked('Focalized_networkOperationView')
@walkthrough('PC Auto Save Simple Setup leaves the stock menu closed', role='test',
             feature='focalized_ui')
def simple_setup(camera, guide):
    from fujimod.emulator import registers

    target = camera.catalog.entry['id']
    function, origin = {
        'x70-110': (0x00cc0c28, 0x00cbd400),
        'xe2-411': (0x00cd7e64, 0x00cd46fc),
    }[target]
    requests = []

    class SetupRequest(CallTrace):
        def _hit(self, cpu, routine):
            if cpu.reg_read(registers.R0) == 2:
                requests.append((camera.render_probe()['ui_mode'],
                                 camera.word(function), camera.word(origin)))

    selector = camera.symbols['ui_select_next_operation_state']
    with _require_stock_cursor_inactive(camera):
        with guide.step('Start PC Auto Save from the shooting display'):
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
        page = _connection_settings(camera)
        options = _open_child(camera, page, 'PC AUTO SAVE SETTING')
        with SetupRequest(camera, {'Fuji operation selector': selector}):
            _select_row(camera, options, 'SIMPLE SETUP')
            camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes['play']
                              and camera.focalized_ui_menu.open(camera.board)
                              and camera.focalized_ui_display.owns_display(camera.board),
                              'Fuji starts PC Auto Save under the FocalUI panel',
                              seconds=8, track_frames=False)
        assert requests == [(camera.catalog.modes['setup'], 6, 1)], requests


@needs_linked('Focalized_networkOperationView')
@walkthrough('Manual Setup offers both connection methods in FocalUI', role='test',
             feature='focalized_ui')
def manual_setup_choices(camera, guide):
    with _require_stock_cursor_inactive(camera):
        options = _open_child(camera, _connection_settings(camera), 'PC AUTO SAVE SETTING')
        with guide.step('Open Manual Setup'):
            _select_row(camera, options, 'MANUAL SETUP')
            _wait_focalized_ui_page(camera, 'Select From Network List',
                lambda p: p.depth > options.depth and p.item_count == 2 and
                _page_text(p.focused_label) == 'SELECT FROM NETWORK LIST')
        with guide.step('Move to Enter SSID'):
            _press_camera_contact(camera, 'down')
            _wait_focalized_ui_page(camera, 'Enter SSID',
                lambda p: p.depth > options.depth and _page_text(p.focused_label) == 'ENTER SSID')
        with guide.step('Back returns to PC Auto Save Setting'):
            _press_camera_contact(camera, 'back')
            _wait_focalized_ui_page(camera, 'PC Auto Save Setting',
                lambda p: p.depth == options.depth and _page_text(p.focused_label) == 'MANUAL SETUP')
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['setup']


@needs_linked('x70_menu_style_focalized_only')
@walkthrough('Previous connection details stay in FocalUI', role='test', feature='focalized_ui')
def previous_connection(camera, guide):
    title = 'DETAILS OF PREVIOUS CONNECTION'
    with _require_stock_cursor_inactive(camera):
        page = _connection_settings(camera)
        page = _open_child(camera, page, 'WIRELESS SETTINGS')
        page = _open_child(camera, page, 'PC AUTO SAVE SETTINGS')
        with guide.step('Open previous connection details'):
            details = _open_child(camera, page, title)
            assert details.item_count == 0
            assert _page_text(details.title) == title
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['setup']
            assert camera.focalized_ui_display.owns_display(camera.board)
        with guide.step('Back returns to PC Auto Save Settings'):
            _press_camera_contact(camera, 'back')
            _wait_focalized_ui_page(camera, 'PC Auto Save Settings',
                                    lambda current: current.depth == page.depth
                                    and _page_text(current.focused_label.utf8) == title)
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['setup']


@needs_linked('Focalized_networkOperationView')
@walkthrough('PC Auto Save accepts touch and button input on the shared keyboard',
             role='test', feature='focalized_ui')
@needs_capability('touchscreen')
def manual_setup_keyboard(camera, guide):
    from tools.walkthroughs.text_entry import accept, keyboard, published_keyboard, type_character, type_text

    def page(title):
        return _wait_focalized_ui_page(camera, title, lambda p: _page_text(p.title) == title)

    with _require_stock_cursor_inactive(camera):
        options = _open_child(camera, _connection_settings(camera), 'PC AUTO SAVE SETTING')
        _select_row(camera, options, 'MANUAL SETUP')
        manual = _wait_focalized_ui_page(camera, 'Manual Setup',
            lambda p: p.depth > options.depth and p.item_count == 2)
        with guide.step('Enter a network name by touch and with the selector'):
            _select_row(camera, manual, 'ENTER SSID')
            page('ENTER SSID')
            assert keyboard(camera)['text'] == ''
            type_character(camera, 'q', touch=True)
            type_character(camera, 'w')
            assert keyboard(camera)['text'] == 'qw'
        with guide.step('Set the network name and choose WPA/WPA2'):
            accept(camera, touch=True)
            security = page('SECURITY TYPE')
            for _ in range(2):
                previous = _page_text(security.focused_value)
                if previous == 'WPA/WPA2':
                    break
                _press_camera_contact(camera, 'down')
                security = _wait_focalized_ui_page(camera, 'Next security type',
                    lambda p: _page_text(p.focused_value) != previous)
            assert _page_text(security.focused_value) == 'WPA/WPA2'
            _press_camera_contact(camera, 'ok')
            page('ENTER PASSWORD')
            assert keyboard(camera)['text'] == ''
        with guide.step('Tap Q and enter W with the selector and OK'):
            type_character(camera, 'q', touch=True)
            type_character(camera, 'w')
            assert keyboard(camera)['text'] == 'qw'
        with guide.step('Back discards the password'):
            _press_camera_contact(camera, 'back')
            page('SECURITY TYPE')
            assert not published_keyboard(camera)['opened']

        with guide.step('Submit a test password to the camera'):
            _press_camera_contact(camera, 'ok')
            page('ENTER PASSWORD')
            assert keyboard(camera)['text'] == ''
            type_text(camera, 'testWifi', touch=True)
            assert keyboard(camera)['text'] == 'testWifi'
            accept(camera, touch=True)
            _wait_focalized_ui_page(camera, 'Fuji starts the connection',
                lambda p: _page_text(p.focused_label) == 'Connecting to the Wi-Fi router.')
            assert not published_keyboard(camera)['opened']
