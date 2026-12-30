"""The Focalized shooting menu through native camera input."""

from contextlib import contextmanager, nullcontext
from importlib import import_module

from fujimod.walkthroughs import ref, walkthrough
from emulator.testbed.guest_calls import guest_call
from tools.walkthroughs.applicability import has_capability, needs_capability, needs_linked
from tools.focalized_ui.drawn_text import drawn_texts
from tools.focalized_ui.observation import ROW_TOGGLE
from tools.walkthroughs.display import capture_display
from tools.walkthroughs.fixtures import card_files, mounted_lens, still_capture_inputs
from tools.walkthroughs.progress import TICKS_PER_SECOND
from tools.walkthroughs.waits import wait_focalized_ui_started
from tools.walkthroughs.target import stock_setting_ids
from .hero import (
    SETUP_TAB, _app_row, _app_snapshot, _enter_focalized_ui_tab, _move_popup_to, _move_to_tab, _page_text,
    _page_title,
    _popup_label, _press_focalized_ui, _selected_row, _setting_value, _wait_focalized_ui_page,
)
from .menu_walk import _iso_current, _iso_stock_choices, _press_camera_contact, _require_stock_cursor_inactive
from .submenu_types import CWB_SCENE, FILM_FILES
from tools.walkthroughs.stock_settings import value as stock_value
from .hero import SECTIONED_MENU

# Every guide here walks the sectioned menu.
WALKTHROUGH_NEEDS_LINKED = (SECTIONED_MENU,)


@needs_linked('Focalized_networkOperationView')
@walkthrough('FocalUI retains the display into Wireless Communication', role='test')
def wireless_direct(camera, guide):
    with _require_stock_cursor_inactive(camera):
        # Capture before the radio starts.
        with guide.step('Find Wireless Communication in the FocalUI Shooting menu'):
            _press_camera_contact(camera, 'menu')
            page = _wait_focalized_ui_page(camera, 'the Shooting menu', lambda p: p.depth == 1)
            for _ in range(page.item_count):
                if _page_text(page.focused_label.utf8) == 'WIRELESS COMMUNICATION':
                    break
                previous = page.focused
                _press_camera_contact(camera, 'down')
                page = _wait_focalized_ui_page(camera, 'the next Shooting row',
                                               lambda p: p.focused != previous)
            assert _page_text(page.focused_label.utf8) == 'WIRELESS COMMUNICATION'
        _press_camera_contact(camera, 'ok')
        camera.wait_until(lambda: camera.render_probe()['ui_mode'] == 7
                          and camera.focalized_ui_menu.open(camera.board)
                          and camera.focalized_ui_display.owns_display(camera.board),
                          'Fuji starts wireless under the FocalUI panel',
                          seconds=6, track_frames=False)


@needs_linked('Focalized_networkOperationView')
@walkthrough('Wireless assigned to Fn starts under FocalUI', role='test', feature='focalized_ui')
def wireless_shortcut(camera, guide):
    from fujimod.emulator import registers
    from tools.walkthroughs.call_trace import CallTrace

    setting = stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_FUNC_SET']
    assignment = guest_call(camera.board, camera.symbols['uicom_map_setting_code'], setting, 28, 0, 1)
    guest_call(camera.board, camera.symbols['ui_setting_set_current_profile_value_forward'],
               setting + _selector_left_slot(camera), assignment, 0)
    requests = []

    class WirelessRequest(CallTrace):
        def _hit(self, cpu, routine):
            if cpu.reg_read(registers.R0) != 8:
                return
            assert camera.focalized_ui_display.owns_display(camera.board)
            page = camera.focalized_ui_menu.snapshot(camera.board, any_phase=True)
            assert page and page.text(page.focused_label) == 'Starting Wi-Fi'
            requests.append(camera.render_probe()['ui_mode'])

    with guide.step('Start at live view with Wireless Communication assigned to Fn'):
        wait_focalized_ui_started(camera)
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                          and camera.render_probe()['ui_mode'] == camera.catalog.modes['record'],
                          'the shooting display after boot', seconds=8, track_frames=False)
    # The entry hook replays the selector's first instruction once it starts
    # the real request.
    selector = camera.symbols['ui_select_next_operation_state']
    with _require_stock_cursor_inactive(camera), WirelessRequest(camera, {'native selector': selector + 4}):
        _press_camera_contact(camera, 'left')
        camera.wait_until(lambda: camera.render_probe()['ui_mode'] == 7,
                          'Fuji enters Wireless from FocalUI', seconds=10, track_frames=False)
        assert requests == [camera.catalog.modes['record']], requests
        assert camera.focalized_ui_display.owns_display(camera.board)


SECTIONS = (
    ('IMAGE QUALITY', ('IMAGE SIZE', 'SHAPE & ASPECT', 'IMAGE QUALITY', 'MATTE',
                       'LONG EXPOSURE NR', 'PIXEL MAPPING')),
    ('EXPOSURE', ('PROGRAM AE', 'ISO', 'PHOTOMETRY', 'SOFTWARE ND')),
    ('IMAGE PROCESSING', ('WHITE BALANCE', 'FILM SIMULATION', 'GRAIN EFFECT',
                          'COLOR CHROME EFFECT', 'COLOR CHROME FX BLUE', 'SMOOTH SKIN EFFECT',
                          'DYNAMIC RANGE', 'D RANGE PRIORITY', 'TONE CURVE', 'COLOR', 'SHARPNESS',
                          'HIGH ISO NR', 'CLARITY', 'EDIT/SAVE CUSTOM SETTING',
                          'EDIT/SAVE FILM SIMULATION', 'HIDE FILM SIMULATION')),
    ('IMAGE EFFECTS', ('HALATION', 'LIGHT LEAKS', 'FILM BORDERS', 'NEGATIVE', 'DATE STAMP')),
    ('AF/MF SETTING', ('AUTOFOCUS SETTING', 'MF ASSIST', 'MF SNAP FOCUS', 'ZONE FOCUS',
                       'INTERLOCK SPOT AE & FOCUS AREA', 'TOUCH SCREEN MODE')),
    ('LENS SETTING', ('WIDE CONVERSION LENS', 'DIGITAL FOCAL LENGTH', 'MOUNT ADAPTOR SETTING',
                      'LENS MODULATION OPTIMIZER', 'IS MODE', 'SHOOT WITHOUT LENS',
                      'APERTURE SETTING')),
    ('SHOOTING SETTING', ('DISPOSABLE CAMERA MODE', 'SELF-TIMER', 'SHUTTER TYPE',
                          'INTERVAL TIMER SHOOTING', 'INTERVAL PRIORITY MODE',
                          'INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING', 'WIRELESS COMMUNICATION')),
    ('FLASH SETTING', ('FLASH SET-UP',)),
    ('MOVIE SETTING', ('MOVIE SET-UP',)),
)
# Rows a body may lack: stock rows by their SHOOTING MENU key, mod rows by
# whether the build has them.
STOCK_ROWS = {'TOUCH SCREEN MODE': 0xc7, 'WIDE CONVERSION LENS': 0x6e, 'DIGITAL FOCAL LENGTH': 0x6b,
              'MOUNT ADAPTOR SETTING': 0x09, 'LENS MODULATION OPTIMIZER': 0x67, 'IS MODE': 0x3a,
              'SHOOT WITHOUT LENS': 0x0a, 'APERTURE SETTING': 0x6f}
MOD_ROWS = {'SOFTWARE ND', 'MF SNAP FOCUS', 'ZONE FOCUS', 'INTERVAL PRIORITY MODE',
            'INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING'}


def _sections(camera):
    stock = camera._menu_references().stock
    keys = {row['key'] for row in stock.nodes[stock.pointer('ui_shooting_menu_node')]['rows']}
    built = {item.get('label_text') for item in camera.inventory.items.values()}
    def present(label):
        if label in STOCK_ROWS:
            return STOCK_ROWS[label] in keys
        return label in built if label in MOD_ROWS else True
    return tuple((heading, tuple(filter(present, labels))) for heading, labels in SECTIONS)


def _set_program_ae(camera):
    """Program AE from the controls the body has: the X70's auto lever and
    aperture ring are absent on the X-E2, whose shutter dial (and, with a lens,
    ring) select the exposure mode."""
    from fujimod.emulator.catalog import resolve_firmware
    controls = resolve_firmware(camera.catalog.firmware_id)['physical_controls']['controls']
    camera.return_to_shooting()
    if 'auto_mode_selector_lever' in controls:
        camera.set_control_position('auto_mode_selector_lever', 'manual',
                                    lambda: camera.word('ui_input_settings') in (33, 34, 35, 36))
    camera.set_control_position('shutter_speed_dial', 'A',
                                lambda: camera.word('ui_input_settings') in (33, 35))
    if 'aperture_ring' in controls:
        camera.set_control_position('aperture_ring', 'A',
                                    lambda: camera.word('ui_input_settings') == 33)


def _shooting_page(camera):
    camera.press('menu', navigation=True, capture=False)
    return _wait_focalized_ui_page(
        camera, 'the sectioned SHOOTING MENU',
        lambda page: _page_title(page) == 'SHOOTING MENU' and page.item_count > 0,
        settle=True)


def _focus(camera, page, label):
    start = page.focused
    while _selected_row(page) != label:
        page = _press_focalized_ui(camera, 'down', f'next row toward {label}', settle=True)
        assert page.focused != start, (label, 'the list wrapped before reaching the row')
    return page


@walkthrough('Show the stock exposure mode in EXPOSURE', role='test', feature='focalized_ui')
def program_ae(camera, guide):
    with guide.step('Set the exposure dials to P'):
        _set_program_ae(camera)
    with guide.step('Open SHOOTING MENU and scroll to EXPOSURE'):
        _focus(camera, _shooting_page(camera), 'ISO')
    with guide.step('PROGRAM AE appears before ISO and focus skips it'):
        drawn = drawn_texts(camera.board, camera.symbols)
        assert 'EXPOSURE' in drawn and 'PROGRAM AE' in drawn, drawn
        page = _press_focalized_ui(camera, 'up', 'the preceding selectable row', settle=True)
        assert _selected_row(page) not in ('EXPOSURE', 'PROGRAM AE')


def _rows(camera, page):
    seen = camera.focalized_ui_menu.observed(camera.board)
    assert seen is not None and not seen.truncated and seen.row_count == page.item_count
    return tuple(seen.rows[:seen.row_count])


def _inventory(camera, page):
    """Read the complete presented tree, including rows outside the viewport."""
    sections = _sections(camera)
    expected = [label for heading, labels in sections for label in (heading, *labels)]
    ids = _rows(camera, page)
    rows = [_app_row(camera, index) for index in range(page.item_count)]
    labels = [_page_text(row.label.utf8) for row in rows]
    assert labels == expected, (labels, expected)
    assert rows[labels.index('HIDE FILM SIMULATION')].opens and rows[-1].opens
    for label in ('PROGRAM AE', *(heading for heading, _ in sections)):
        assert rows[labels.index(label)].disabled, label
    return ids, tuple(label for label, row in zip(labels, rows) if not row.disabled)


def _dial_to(camera, page, labels, label, *, settle=False):
    start = labels.index(_selected_row(page))
    end = labels.index(label)
    forward = (end - start) % len(labels)
    steps = forward if forward <= len(labels) // 2 else forward - len(labels)
    if not steps:
        return page
    # Each detent still goes through the camera's physical command control.
    camera.turn_control('command_control', steps)
    title = _page_title(page)
    return _wait_focalized_ui_page(
        camera, f'{label} is focused',
        lambda current: _page_title(current) == title and _selected_row(current) == label,
        settle=settle)


def _capture(camera, guide, name):
    camera._capture(allow_selection_change=True)
    frame = capture_display(camera, diagnostics=False)
    assert frame is not None
    (guide.output / f'{name}.png').write_bytes(frame.png())


def _press(camera, key, description, *, predicate):
    camera.press(key, navigation=True, capture=False)
    return _wait_focalized_ui_page(camera, description, predicate)


def _open_and_back(camera, page, labels, label):
    page = _dial_to(camera, page, labels, label)
    index = page.focused
    camera.press('ok', navigation=True, capture=False)

    # A row Focal has no page for (X-E2S MOUNT ADAPTOR SETTING) opens stock's
    # own list, which takes the display from Focal.
    def opened():
        if camera.menu()['owner'] == 'stock':
            return True
        current = _app_snapshot(camera)
        return current is not None and (current.popup_open or _page_title(current) != 'SHOOTING MENU')
    camera.wait_until(opened, f'{label} opens', seconds=15)
    return _press(
        camera, 'back', f'{label} regains focus',
        predicate=lambda current: not current.popup_open and
        _page_title(current) == 'SHOOTING MENU' and current.focused == index)


def _choose_ae_bkt(camera):
    from emulator.viewer.stock_menu import descriptor

    camera.return_to_shooting()
    if 'Focalized_openDriveShortcut' in camera.symbols:
        _open_drive(camera)
        _focus_popup_option(camera, 7)
        _press_camera_contact(camera, 'ok')
        camera.wait_until(lambda: _drive_mode(camera) == 4
                          and camera.focalized_ui_menu.closed(camera.board),
                          'AE BKT is applied and DRIVE closes', seconds=6, track_frames=False)
        return
    camera.press('drive', navigation=True, capture=False)
    menu = camera.menu()
    drive = menu['parent_pointer'] or menu['pointer']
    rows = descriptor(camera.board.read_memory, drive, camera.catalog.menu_layout,
                      root_count=camera.catalog.data['menus']['root_count'])['raw_items']
    target, = (row['child_pointer'] for row in rows if row['value'] == 7)
    if menu['parent_pointer']:
        camera.press('left', navigation=True, capture=False)
    camera.until('down', lambda current: current['pointer'] == target, 16)
    camera.press('menu', capture=False)
    camera.return_to_shooting()


def _drive_mode(camera):
    return stock_value(camera, 'cont_mode')


def _live_choice(camera):
    # The menu publishes its options before the first composed wheel reaches the LCD.
    camera.wait_until(lambda: not camera.focalized_ui_menu.presentation_pending(camera.board),
                      'the live picker reaches the display', seconds=6, track_frames=False)
    seen = camera.focalized_ui_menu.observed(camera.board)
    assert seen.depth == 1 and seen.live_picker and not seen.picker and not seen.leaving
    assert seen.live_count and seen.live_count == seen.options_listed
    return seen


def _open_drive(camera):
    _press_camera_contact(camera, 'drive')
    page = _wait_focalized_ui_page(camera, 'FocalUI DRIVE picker', lambda p: p.popup_open)
    _live_choice(camera)
    return page


def _focus_popup_option(camera, key):
    seen = camera.focalized_ui_menu.observed(camera.board)
    options = list(seen.option_keys[:seen.options_listed])
    target = options.index(key)
    assert seen.option_allowed[target], (key, options)
    page = _wait_focalized_ui_page(camera, 'the shortcut options', lambda p: p.popup_open)
    for _ in options:
        if page.popup_focused == target:
            label = _page_text(page.popup_focused_label.utf8)
            assert label
            return label
        previous = page.popup_focused
        _press_camera_contact(camera, 'down' if previous < target else 'up')
        page = _wait_focalized_ui_page(camera, 'the next shortcut option', lambda p:
            p.popup_open and p.popup_focused != previous)
    raise AssertionError(f'The shortcut did not focus key {key}')


@needs_linked('Focalized_openDriveShortcut')
@walkthrough('DRIVE stays in FocalUI and applies a capture mode', role='test', feature='focalized_ui')
def cursor_free_drive(camera, guide):
    with _require_stock_cursor_inactive(camera):
        original = _drive_mode(camera)
        with guide.step('Open DRIVE'):
            page = _open_drive(camera)
        seen = camera.focalized_ui_menu.observed(camera.board)
        assert {0, 1, 5, 6, 7, 8, 9, 13, 15 << 16, (15 << 16) | 1} <= set(
            seen.option_keys[:seen.options_listed])
        assert page.popup_focused == page.popup_current
        _focus_popup_option(camera, 1)
        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                          'DRIVE cancels to live view', seconds=6, track_frames=False)
        assert _drive_mode(camera) == original

        for key, mode in ((1, 1), (7, 4), (0, 0)):
            _open_drive(camera)
            _focus_popup_option(camera, key)
            _press_camera_contact(camera, 'ok')
            camera.wait_until(lambda: _drive_mode(camera) == mode
                              and camera.focalized_ui_menu.closed(camera.board),
                              f'Drive mode {mode} is applied', seconds=6, track_frames=False)
            _open_drive(camera)
            assert camera.focalized_ui_menu.observed(camera.board).picker_current == key
            _press_camera_contact(camera, 'back')
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                              'the DRIVE picker closes', seconds=6, track_frames=False)
        with guide.step('Return to live view with single-frame drive'):
            assert _drive_mode(camera) == 0 and not camera.menu_is_open()


@needs_linked('Focalized_openDriveShortcut')
@walkthrough('DRIVE changes rates and bracket steps in FocalUI', role='test', feature='focalized_ui')
def cursor_free_drive_details(camera, guide):
    target = camera.catalog.entry['id']
    settings = stock_setting_ids(target)
    menu = camera.focalized_ui_menu
    read = camera.symbols['ui_setting_current_value']
    root = camera.word(camera.symbols['menu_tree_roots'] + 4 * 0x80)
    entries = (
        (1, 1, 'CONTINUOUS_FPS', 'Continuous rate'),
        (7, 4, 'BRACKET', 'AE BKT step'),
        (8, 8, 'ISO_BKT', 'ISO BKT step'),
        (9, 9, 'WB_BKT', 'White Balance BKT step'),
    )
    children = {row['key']: row['child'] for row in _iso_stock_choices(camera, root)}

    def selected_label():
        page = menu.snapshot(camera.board, any_phase=True)
        return _page_text(page.popup_focused_label.utf8) if page and page.popup_open else ''

    def close(button):
        _press_camera_contact(camera, button)
        _wait_for_shortcut_close(camera)

    with _require_stock_cursor_inactive(camera):
        for mode, effective_mode, name, label in entries:
            setting = settings['UI_SETP_' + name]
            choices = [row['key'] for row in _iso_stock_choices(camera, children[mode])
                       if not row['disabled']]
            opening_mode = _drive_mode(camera)
            opening = guest_call(camera.board, read, setting)
            alternate = choices[(choices.index(opening) + 1) % len(choices)]
            assert alternate != opening, (target, name, choices)

            with guide.step(f'Change and cancel the {label}'):
                _open_drive(camera)
                opening_label = _focus_popup_option(camera, mode)
                _press_camera_contact(camera, 'right')
                camera.wait_until(lambda: selected_label() and selected_label() != opening_label,
                                  f'{label} changes in the picker', seconds=4, track_frames=False)
                alternate_label = selected_label()
                assert _drive_mode(camera) == opening_mode
                assert guest_call(camera.board, read, setting) == opening
                close('back')
                assert _drive_mode(camera) == opening_mode
                assert guest_call(camera.board, read, setting) == opening

            with guide.step(f'Apply and restore the {label}'):
                _open_drive(camera)
                assert _focus_popup_option(camera, mode) == opening_label
                _press_camera_contact(camera, 'right')
                camera.wait_until(lambda: selected_label() == alternate_label,
                                  f'{label} selects the same value', seconds=4, track_frames=False)
                close('ok')
                assert (_drive_mode(camera), guest_call(camera.board, read, setting)) == (
                    effective_mode, alternate)
                _open_drive(camera)
                assert _focus_popup_option(camera, mode) == alternate_label
                _press_camera_contact(camera, 'left')
                camera.wait_until(lambda: selected_label() == opening_label,
                                  f'{label} returns to its original value', seconds=4, track_frames=False)
                close('ok')
                assert guest_call(camera.board, read, setting) == opening

        _open_drive(camera)
        _focus_popup_option(camera, 0)
        close('ok')
        assert _drive_mode(camera) == 0


@needs_linked('Focalized_openDriveShortcut', 'FM_customSettingsBkt_driveKey')
@walkthrough('DRIVE selects Custom Settings BKT in FocalUI', role='test', feature='focalized_ui')
def cursor_free_drive_custom_bracket(camera, guide):
    menu = camera.focalized_ui_menu
    category = camera.word('FM_customSettingsBkt_driveKey')
    assert category >= 32
    assert camera.word('FM_customSettingsBkt_driveStatus') == 0
    key = (category << 16) | 1

    def close(button):
        _press_camera_contact(camera, button)
        _wait_for_shortcut_close(camera)

    with _require_stock_cursor_inactive(camera):
        opening = _drive_mode(camera)
        activations = camera.word('FM_customSettingsBkt_driveActivations')
        with guide.step('Find Custom Settings BKT and cancel'):
            _open_drive(camera)
            keys = [row['value'] for row in camera.menu()['raw_items']]
            assert keys[:4] == [0, 1, key, 7], keys  # Still, Continuous, C BKT, AE BKT
            assert _focus_popup_option(camera, key) == 'CUSTOM SETTINGS BKT'
            close('back')
            assert camera.word('FM_customSettingsBkt_driveActivations') == activations
            assert _drive_mode(camera) == opening

        with guide.step('Apply Custom Settings BKT and reopen DRIVE'):
            _open_drive(camera)
            _focus_popup_option(camera, key)
            close('ok')
            assert camera.word('FM_customSettingsBkt_drive') == 1
            assert camera.word('FM_customSettingsBkt_driveActivations') == activations + 1
            assert _drive_mode(camera) == 5
            _open_drive(camera)
            assert menu.observed(camera.board).picker_current == key

        with guide.step('Select Single Frame and release the bracket mode'):
            _focus_popup_option(camera, 0)
            close('ok')
            assert camera.word('FM_customSettingsBkt_drive') == 0
            assert _drive_mode(camera) == 0


@needs_linked('Focalized_openDriveShortcut', 'software_nd_drive_mode')
@still_capture_inputs
@walkthrough('DRIVE applies a burst rate after leaving Software ND', role='test', feature='focalized_ui')
def cursor_free_drive_from_software_nd(camera, guide):
    camera.prepare_still_capture()
    camera.set_control_position('shutter_speed_dial', '1',
                                lambda: camera.word(camera.symbols['ui_input_settings'] + 0xb0) == 28)
    camera.set_focus_mode('mf')
    assert camera.word('software_nd_drive_status') == 0
    nd = guest_call(camera.board, camera.symbols['x70_drive_virtual_key'],
                    camera.symbols['software_nd_drive_mode'])
    assert nd >= 32
    read = camera.symbols['ui_setting_current_value']
    nd_phase = camera.symbols['software_nd_control'] + 8
    rate = stock_setting_ids('x70-110')['UI_SETP_CONTINUOUS_FPS']
    opening = guest_call(camera.board, read, rate)
    assert opening in (1, 5)
    alternate = 5 if opening == 1 else 1

    with _require_stock_cursor_inactive(camera):
        with guide.step('Select Software ND4 in FocalUI'):
            _open_drive(camera)
            # Software ND has one vertical stop. Its strength moves horizontally.
            def nd_key():
                seen = camera.focalized_ui_menu.observed(camera.board)
                return next(key for key in seen.option_keys[:seen.options_listed] if key >> 16 == nd)

            key = nd_key()
            _focus_popup_option(camera, key)
            for _ in range(5):
                if key & 0xffff == 3:
                    break
                _press_camera_contact(camera, 'right')
                camera.wait_until(lambda: nd_key() != key, 'the next ND strength',
                                  seconds=4, track_frames=False)
                key = nd_key()
            assert key == (nd << 16) | 3
            assert _focus_popup_option(camera, key) == 'SOFTWARE ND ND4'
            _press_camera_contact(camera, 'ok')
            _wait_for_shortcut_close(camera)
            camera.wait_until(lambda: camera.word('software_nd_user_selected') == 1
                              and camera.word(nd_phase) == 0,
                              'Software ND owns the capture settings', seconds=20, track_frames=False)

        with guide.step('Cancel DRIVE and resume Software ND4'):
            _open_drive(camera)
            _focus_popup_option(camera, 1)
            _press_camera_contact(camera, 'back')
            _wait_for_shortcut_close(camera)
            camera.wait_until(lambda: camera.word('software_nd_user_selected') == 1
                              and camera.word('software_nd_context') == 0,
                              'Software ND resumes after Back', seconds=20, track_frames=False)

        with guide.step('Set a Continuous rate and release the Software ND owner'):
            _open_drive(camera)
            caption = _focus_popup_option(camera, 1)
            _press_camera_contact(camera, 'right')
            _wait_focalized_ui_page(camera, 'the changed rate', lambda page: page.popup_open
                and _page_text(page.popup_focused_label.utf8) != caption)
            _press_camera_contact(camera, 'ok')
            _wait_for_shortcut_close(camera)
            try:
                # Software ND also uses Continuous. The staged rate is committed
                # after its restoration finishes, on a separate work item.
                camera.wait_until(lambda: camera.word('software_nd_user_selected') == 0
                                  and camera.word(nd_phase) == 0 and _drive_mode(camera) == 1
                                  and camera.word('drive_commit') == 0,
                                  'ordinary Continuous owns the capture settings', seconds=20,
                                  track_frames=False)
            except TimeoutError as error:
                state = camera.board.read_memory(nd_phase - 8, 28).hex()
                raise AssertionError((state, _drive_mode(camera))) from error
            observed = guest_call(camera.board, read, rate)
            assert observed == alternate, (observed, alternate)


@needs_linked('Focalized_postRecordShortcut')
@walkthrough('The AF Mode shortcut opens and applies in FocalUI', role='test', feature='focalized_ui')
def cursor_free_af_mode(camera, guide):
    menu = camera.focalized_ui_menu
    button, setting = {'x70-110': ('up', 0x1ca), 'xe2-411': ('fn', 0x1c8)}[camera.catalog.entry['id']]
    choices = {2: 'SINGLE POINT', 3: 'ZONE', 0: 'WIDE/TRACKING'}
    # Wide starts as AF_MULTI in AF-S. Stock assigns it choice key zero.
    live_modes = {2: 2, 3: 3, 0: 1}
    live_focus = camera.symbols['ui_input_settings'] + 0x54

    def selected_mode():
        return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)

    def open_af_mode(expected):
        _press_camera_contact(camera, button)
        page = _wait_focalized_ui_page(camera, 'FocalUI AF Mode picker', lambda p: p.popup_open)
        seen = _live_choice(camera)
        assert list(seen.option_keys[:seen.options_listed]) == list(choices)
        assert seen.picker_current == expected and page.popup_focused == page.popup_current

    def close_with(button, expected, live):
        _press_camera_contact(camera, button)
        camera.wait_until(lambda: menu.closed(camera.board) and camera.word(live_focus) == live,
                          f'AF Mode returns to live view with {choices[expected]}',
                          seconds=6, track_frames=False)
        assert selected_mode() == expected

    with _require_stock_cursor_inactive(camera):
        original, original_live = selected_mode(), camera.word(live_focus)
        with guide.step('Open AF MODE'):
            open_af_mode(original)
        key = 2 if original != 2 else 3
        assert _focus_popup_option(camera, key) == choices[key]
        assert camera.word(live_focus) == original_live
        close_with('back', original, original_live)

        previous = original
        for key in (2, 0, 3):
            open_af_mode(previous)
            assert _focus_popup_option(camera, key) == choices[key]
            close_with('ok', key, live_modes[key])
            previous = key
        open_af_mode(3)
        close_with('back', 3, live_modes[3])
        with guide.step('Return to live view with Zone AF'):
            assert camera.word(live_focus) == 3 and not camera.menu_is_open()


def _assert_shortcut_symbol(guide, setting, current, keys):
    """Check both size and ink coverage against stock at 720 × 480."""
    import numpy as np
    from PIL import Image

    # Ink bounds and pixel counts at half contrast in stock scanouts.
    # The X70 opens on Suppressed Flash. The X-E2 opens on Auto, with
    # Forced Flash two rows below it. Both timers show the 2-second icon.
    if setting == 'UI_SETP_SELFTIMER':
        key, width, height, ink = 1, 35, 32, 337
    elif current == 2:
        key, width, height, ink = 2, 38, 35, 557
    else:
        key, width, height, ink = 1, 20, 34, 337
    center = 240 + 50 * (keys.index(key) - keys.index(current))
    with Image.open(guide.output / guide.report['steps'][-1]['screenshot']) as image:
        row = np.asarray(image.convert('L').crop((538, center - 22, 612, center + 22)))
    # Measure against the local translucent background, clear of the checkmark.
    mask = row > (255 + np.median(row[:, :2])) / 2
    ys, xs = np.nonzero(mask)
    assert len(xs), (setting, key, 'missing symbol')
    measured = (int(np.ptp(xs)) + 1, int(np.ptp(ys)) + 1, len(xs))
    assert (abs(measured[0] - width) <= 2 and abs(measured[1] - height) <= 2
            and abs(measured[2] - ink) <= ink * 0.10), (setting, key, measured)


def _check_value_shortcut(camera, guide, button, setting_name, keys, live_offset, live_modes):
    setting = stock_setting_ids(camera.catalog.entry['id'])[setting_name]
    read = camera.symbols['ui_setting_current_value']
    live = camera.symbols['ui_input_settings'] + live_offset
    menu = camera.focalized_ui_menu

    def current():
        return guest_call(camera.board, read, setting)

    def open_picker(expected):
        _press_camera_contact(camera, button)
        _wait_focalized_ui_page(camera, 'the FocalUI shortcut picker', lambda p: p.popup_open)
        seen = _live_choice(camera)
        assert list(seen.option_keys[:seen.options_listed]) == keys
        assert seen.picker_current == expected
        return {key for key, allowed in zip(keys, seen.option_allowed) if allowed & 1}

    def close_picker(contact, expected):
        mode = live_modes[expected] if live_modes else guest_call(
            camera.board, camera.symbols['uicom_map_setting_code'], setting, expected, 0, 3)
        _press_camera_contact(camera, contact)
        camera.wait_until(lambda: menu.closed(camera.board) and camera.word(live) == mode,
                          f'the shortcut closes with value {expected}', seconds=6, track_frames=False)
        assert current() == expected

    with _require_stock_cursor_inactive(camera):
        original = current()
        with guide.step('Open the shooting shortcut'):
            allowed = open_picker(original)
        from .live_picker import assert_picker_artwork
        assert_picker_artwork(camera, guide)
        _assert_shortcut_symbol(guide, setting_name, original, keys)
        other = [key for key in keys if key in allowed and key != original]
        assert other, (original, allowed)
        _focus_popup_option(camera, other[0])
        close_picker('back', original)
        previous = original
        for key in (*other, original):
            assert key in open_picker(previous)
            _focus_popup_option(camera, key)
            close_picker('ok', key)
            previous = key
        assert not camera.menu_is_open()


@contextmanager
def _fn_assignment(camera, slot, key):
    base = stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_FUNC_SET']
    read = camera.symbols['ui_setting_get_current_profile_value_forward']
    write = camera.symbols['ui_setting_set_current_profile_value_forward']
    original = guest_call(camera.board, read, base + slot, 0)
    value = guest_call(camera.board, camera.symbols['uicom_map_setting_code'], base, key, 0, 1)
    guest_call(camera.board, write, base + slot, value, 0)
    try:
        yield
    finally:
        guest_call(camera.board, write, base + slot, original, 0)


def _selector_left_slot(camera):
    return {'x70-110': 2, 'xe2-411': 3}[camera.catalog.entry['id']]


def _wait_for_shortcut_close(camera):
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                      and camera.shooting_display(),
                      'the shortcut returns to live view', seconds=7, track_frames=False)
    assert not camera.menu_is_open()


NATIVE_FN_VALUES = (
    ('Image Size', 10, 0x87, 'PIXEL'),
    ('Image Quality', 11, 0x88, 'QUALITY'),
    ('Dynamic Range', 9, 0x89, 'DRANGE'),
    ('Photometry', 13, 0x8f, 'PHOTOMETRYMODE'),
    ('Flash Compensation', 39, 0xa0, 'FLASH_COM'),
    ('Select Custom Setting', 21, 0x9a, 'CUSTOM_SET_CALL'),
)


def _native_fn_options(camera, role):
    node = camera.word(camera.symbols['menu_tree_roots'] + 4 * role)
    return _iso_stock_choices(camera, node)


def _check_native_fn_preview(camera, guide, entries):
    menu = camera.focalized_ui_menu
    target = camera.catalog.entry['id']
    settings = stock_setting_ids(target)
    read = camera.symbols['ui_setting_current_value']

    def open_picker(expected, rows, request=None):
        if request is None:
            _press_camera_contact(camera, 'left')
        else:
            assert guest_call(camera.board, camera.symbols['Focalized_postRecordShortcut'], request)
        _wait_focalized_ui_page(camera, 'the native Fn choices in FocalUI',
            lambda p: p.popup_open, settle=True)
        seen = _live_choice(camera)
        assert list(seen.option_keys[:seen.options_listed]) == [row['key'] for row in rows]
        assert [bool(v & 1) for v in seen.option_allowed[:seen.options_listed]] == [
            not row['disabled'] for row in rows]
        assert seen.picker_current == expected

    def wait_preview(key):
        _focus_popup_option(camera, key)
        camera.wait_until(lambda: (seen := menu.observed(camera.board)) is not None
                          and seen.picker_current == key,
                          'the native setting follows focus', seconds=5, track_frames=False)

    def close_picker(button):
        _press_camera_contact(camera, button)
        _wait_for_shortcut_close(camera)
        camera.wait_until(lambda: not camera.word('FM_StockSettingsExr2_livePreviewing'),
                          'the native preview transaction settles', seconds=5, track_frames=False)

    with _require_stock_cursor_inactive(camera):
        for title, assignment, role, name in entries:
            setting = settings['UI_SETP_' + name]
            # Recipes owns the physical Custom Settings assignment in this
            # bundle. Submit the native role at its menu-request boundary.
            request = role if name == 'CUSTOM_SET_CALL' else None
            assignment_context = (_fn_assignment(camera, _selector_left_slot(camera), assignment)
                                  if request is None else nullcontext())
            with assignment_context:
                def current():
                    if request is not None:
                        return guest_call(camera.board, camera.symbols['ui_translate_setting_value'],
                                          0, role, setting)
                    return guest_call(camera.board, read, setting)

                original = current()
                rows = _native_fn_options(camera, role)
                available = [row['key'] for row in rows if not row['disabled']]
                alternates = [key for key in available if key != original]
                assert alternates, rows
                ring_binding = 'bindings_ring_value' if (
                    name == 'CTLRING_SET' and 'bindings_ring_native' in camera.symbols) else None
                if ring_binding:
                    extended = [key for key in available
                                if key != original and key not in (0, 2, 3, 4, 7)]
                    assert extended, rows
                sharpness = settings['UI_SETP_SHARPNESS']
                if name == 'CUSTOM_SET_CALL':
                    original_sharpness = guest_call(camera.board, read, sharpness)
                    unsaved = 0 if original_sharpness else 4
                    guest_call(camera.board, camera.symbols['ui_apply_setting'], sharpness, unsaved)

                with guide.step(f'Preview {title}'):
                    open_picker(original, rows, request)
                    wait_preview(alternates[0])
                    assert current() == alternates[0]
                    if ring_binding:
                        assert camera.word(ring_binding) == alternates[0]
                        assert guest_call(camera.board, camera.symbols['x70_stock_choice_previewing'],
                                          setting)
                close_picker('back')
                assert current() == original
                if ring_binding:
                    assert camera.word(ring_binding) == original
                    assert not guest_call(camera.board, camera.symbols['x70_stock_choice_previewing'],
                                          setting)
                if name == 'CUSTOM_SET_CALL':
                    assert guest_call(camera.board, read, sharpness) == unsaved

                previous = original
                for key in (*alternates, original):
                    with guide.step(f'Apply {title} choice {key}'):
                        open_picker(previous, _native_fn_options(camera, role), request)
                        wait_preview(key)
                        close_picker('ok')
                        assert current() == key
                        previous = key
                if name == 'CUSTOM_SET_CALL':
                    guest_call(camera.board, camera.symbols['ui_apply_setting'],
                               sharpness, original_sharpness)

                if ring_binding:
                    with guide.step('Back clears a ring preview after focus returns to its opening value'):
                        open_picker(original, rows)
                        wait_preview(extended[0])
                        wait_preview(original)
                        close_picker('back')
                        assert camera.word(ring_binding) == original and current() == original
                        assert not guest_call(camera.board, camera.symbols['x70_stock_choice_previewing'],
                                              setting)


@needs_linked('Focalized_nativeFnPickerEnd')
@walkthrough('Fn image settings preview and commit in FocalUI', role='test', feature='focalized_ui')
def cursor_free_native_fn_image(camera, guide):
    _check_native_fn_preview(camera, guide, NATIVE_FN_VALUES[:3])


@needs_linked('Focalized_nativeFnPickerEnd')
@walkthrough('Fn shooting settings preview and commit in FocalUI', role='test', feature='focalized_ui')
def cursor_free_native_fn_exposure(camera, guide):
    entries = NATIVE_FN_VALUES[3:]
    if camera.catalog.entry['id'] == 'x70-110':
        entries += (('Control Ring Setting', 42, 0xac, 'CTLRING_SET'),)
    _check_native_fn_preview(camera, guide, entries)


@needs_capability('control:focus_mode_selector')
@needs_linked('Focalized_nativeFnPickerEnd')
@walkthrough('Stock shooting messages stay off the Fn picker', role='test', feature='focalized_ui')
def native_fn_picker_over_messages(camera, guide):
    """X-E2 4.11: stock's MF guide (FOCUS CHECK, INSTANT AF) stays up for
    seconds after the focus selector reaches M. FocalUI shows stock's text as
    the shooting display's message lines, and they drew over the IMAGE QUALITY
    picker an Fn button opened."""
    image_quality = NATIVE_FN_VALUES[1]
    with _require_stock_cursor_inactive(camera), \
            _fn_assignment(camera, _selector_left_slot(camera), image_quality[1]):
        with guide.step('Set the focus mode selector to M'):
            lines = _lines_at_mf(camera)
        with guide.step('Press the Fn button for IMAGE QUALITY'):
            _press_camera_contact(camera, 'left')
            _wait_focalized_ui_page(camera, 'the IMAGE QUALITY picker', lambda p: p.popup_open,
                                    settle=True)
            texts = _texts(camera)
            assert not set(lines) & set(texts), (lines, texts)
            seen = camera.focalized_ui_menu.observed(camera.board)
            assert list(seen.option_keys[:seen.options_listed]) == [
                row['key'] for row in _native_fn_options(camera, image_quality[2])]
        with guide.step('Press DISP/BACK to keep the current IMAGE QUALITY'):
            _press_camera_contact(camera, 'back')
            _wait_for_shortcut_close(camera)


@needs_capability('control:focus_mode_selector')
@walkthrough('Stock shooting messages stay off the menu', role='test', feature='focalized_ui')
def menu_over_messages(camera, guide):
    """The same message lines over the FocalUI menu MENU/OK opens."""
    with _require_stock_cursor_inactive(camera):
        with guide.step('Set the focus mode selector to M'):
            lines = _lines_at_mf(camera)
            if has_capability(camera, 'control:af_lock_button'):
                # The guide can draw each word as a separate text item.
                words = ' '.join(lines).split()
                pairs = set(zip(words, words[1:]))
                assert {('FOCUS', 'CHECK'), ('INSTANT', 'AF')} <= pairs, lines
        with guide.step('Press MENU/OK'):
            _press_camera_contact(camera, 'menu')
            _wait_focalized_ui_page(camera, 'the Shooting menu', lambda p: p.depth == 1, settle=True)
            texts = _texts(camera)
            assert not set(lines) & set(texts), (lines, texts)
        camera.return_to_shooting()


def _lines_at_mf(camera):
    """FocalUI text a second after the focus selector reaches M.
    On the X-E2 and X-E2S this includes the manual focus guide. On the X70
    stock draws the hints outside FocalUI's text layers."""
    camera.set_focus_mode('mf')
    target = camera.board.virtual_ticks + TICKS_PER_SECOND
    camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'a second at M',
                      seconds=2, until_tick=target)
    return _texts(camera)


def _texts(camera):
    return drawn_texts(camera.board, camera.symbols)


def _assert_shooting_without_picker(camera):
    # The shooting layer can own the display while the menu is closed.
    assert camera.focalized_ui_menu.closed(camera.board)
    assert camera.shooting_display() and not camera.menu_is_open()


def _check_native_fn_cycles(camera, guide, entries):
    settings = stock_setting_ids(camera.catalog.entry['id'])
    read = camera.symbols['ui_setting_current_value']
    for name, assignment, role, setting in entries:
        code = settings['UI_SETP_' + setting]
        with _fn_assignment(camera, _selector_left_slot(camera), assignment):
            values = [row['key'] for row in _native_fn_options(camera, role) if not row['disabled']]
            original = guest_call(camera.board, read, code)
            assert len(values) > 1 and original in values
            index = values.index(original)
            with guide.step(f'Cycle {name} through every available value'):
                for offset in range(1, len(values) + 1):
                    _press_camera_contact(camera, 'left')
                    camera.advance(7_200_000)
                    _assert_shooting_without_picker(camera)
                    expected = values[(index + offset) % len(values)]
                    assert guest_call(camera.board, read, code) == expected, (name, expected, values)


@needs_linked('Focalized_directFnCycle')
@walkthrough('Fn cycles native settings without opening a menu', role='test', feature='focalized_ui')
def cursor_free_native_fn_cycles(camera, guide):
    entries = [('Face Detection', 22, 0x8c, 'FACEDETECT'),
               ('Preview Picture Effect', 24, 0xa4, 'FILM_SIM_SET'),
               ('Shutter Type', 40, 0xa9, 'SHUTTER_TYPE')]
    if camera.catalog.entry['id'] == 'x70-110':
        entries.append(('Conversion Lens', 36, 0x99, 'LENS_CONV_SETTING'))

    with _require_stock_cursor_inactive(camera):
        _check_native_fn_cycles(camera, guide, entries)


@needs_linked('Focalized_directFnCycle')
@needs_capability('interchangeable_lens')
@mounted_lens('xc16-50-lens')
@walkthrough('Fn cycles COMMAND DIAL with a lens without an aperture ring', role='test', feature='focalized_ui')
def cursor_free_native_fn_command_dial(camera, guide):
    # Stock offers COMMAND DIAL only when the lens leaves the aperture to the body.
    with _require_stock_cursor_inactive(camera):
        _check_native_fn_cycles(camera, guide, [('Command Dial', 46, 0xab, 'CMD_DIAL')])


@needs_linked('Focalized_directFnCycle')
@walkthrough('Fn cycles Preview Exposure/WB only in Manual', role='test', feature='focalized_ui')
def cursor_free_native_fn_manual_exposure(camera, guide):
    target = camera.catalog.entry['id']
    manual = ('Preview Exposure/WB', 41, 0xaa, 'THROUGH_EXP_PREV')
    code = stock_setting_ids(target)['UI_SETP_' + manual[3]]
    read = camera.symbols['ui_setting_current_value']
    mode = camera.symbols['ui_input_settings']

    with _require_stock_cursor_inactive(camera):
        if target == 'x70-110':
            _set_program_ae(camera)
        else:
            # The X-E2 emulator has no lens aperture contact. Set the
            # aperture-dependent record mode through Fuji's input setter.
            guest_call(camera.board, camera.symbols['ui_input_set_record_mode'], 33)
            guest_call(camera.board, camera.symbols['ui_input_swap_state'], 0)
        assert camera.word(mode) == 33
        with guide.step('Preview Exposure/WB keeps its value in Program'):
            opening = guest_call(camera.board, read, code)
            with _fn_assignment(camera, _selector_left_slot(camera), manual[1]):
                _press_camera_contact(camera, 'left')
                camera.advance(7_200_000)
                assert guest_call(camera.board, read, code) == opening
                _assert_shooting_without_picker(camera)

        camera.set_control_position('shutter_speed_dial', '250',
                                    lambda: camera.word(mode) in (34, 36))
        if target == 'x70-110':
            camera.set_control_position('aperture_ring', '8',
                                        lambda: camera.word(mode) == 36)
        else:
            # The X-E2 emulator has no lens aperture contact. Use Fuji's
            # input setter to establish Manual before pressing physical Fn.
            guest_call(camera.board, camera.symbols['ui_input_set_record_mode'], 36)
            guest_call(camera.board, camera.symbols['ui_input_swap_state'], 0)
        assert camera.word(mode) == 36
        _check_native_fn_cycles(camera, guide, (manual,))


def _check_iso_shortcut(camera, guide, part):
    menu = camera.focalized_ui_menu
    role = camera.word(camera.symbols['menu_tree_roots'] + 4 * 0x85)

    def open_picker():
        _press_camera_contact(camera, 'left')
        _wait_focalized_ui_page(camera, 'the FocalUI ISO shortcut',
                                lambda p: p.popup_open and _page_title(p) == 'ISO', settle=True)
        seen = _live_choice(camera)
        rows = list(zip(seen.option_keys[:seen.options_listed], seen.option_allowed))
        stock_keys = [option['key'] for option in options]
        # The X-E2's Shooting picker can retain the hidden low ISO row
        # after boot. It must remain disabled when opened from Fn.
        extra = [key for key, _ in rows if key not in stock_keys]
        assert not extra or (camera.catalog.entry['id'] == 'xe2-411' and extra == [0])
        assert [key for key, status in rows if key in stock_keys or status & 1] == stock_keys
        assert [key for key, status in rows if status & 1] == [option['key'] for option in allowed]

    def edit_auto_base():
        setting = stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_ISOAUTO_SET_BASE']

        def read():
            return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)

        def open_base():
            _press_camera_contact(camera, 'ok')
            _wait_focalized_ui_page(camera, 'the AUTO1 default sensitivity options',
                                    lambda p: p.popup_open, settle=True)
            seen = menu.observed(camera.board)
            return [key for key, status in zip(seen.option_keys[:seen.options_listed],
                                                seen.option_allowed) if status & 1]

        def choose(key):
            _focus_popup_option(camera, key)
            _wait_focalized_ui_page(camera, 'the focused default sensitivity',
                                    lambda p: p.popup_open, settle=True)
            _press_camera_contact(camera, 'ok')
            _wait_focalized_ui_page(camera, 'the AUTO1 profile after editing',
                                    lambda p: not p.popup_open and p.item_count == 3, settle=True)
            assert read() == key

        original = read()
        alternate = next(key for key in open_base() if key != original)
        choose(alternate)
        assert original in open_base()
        choose(original)

    def apply(option, edit_profile=False):
        _focus_popup_option(camera, option['key'])
        if option['child']:
            # Wait for the selected profile to be presented before pressing OK.
            _wait_focalized_ui_page(camera, 'the focused AUTO ISO profile',
                                    lambda p: p.popup_open, settle=True)
        _press_camera_contact(camera, 'ok')
        if option['child']:
            page = _wait_focalized_ui_page(camera, 'the AUTO ISO profile settings',
                lambda p: p.depth == 2 and not p.popup_open and p.item_count == 3,
                settle=True)
            assert _page_title(page) == option['label']
            if edit_profile:
                edit_auto_base()
            _press_camera_contact(camera, 'back')
            page = _wait_focalized_ui_page(camera, 'ISO after the profile settings',
                                    lambda p: p.popup_open and _page_title(p) == 'ISO', settle=True)
            returned = _live_choice(camera)
            assert returned.picker_current == option['key']
            assert returned.option_keys[page.popup_focused] == option['key']
            _press_camera_contact(camera, 'back')
        _wait_for_shortcut_close(camera)
        assert _iso_current(camera) == option['key']

    with _fn_assignment(camera, _selector_left_slot(camera), 0), _require_stock_cursor_inactive(camera):
        options = _iso_stock_choices(camera, role)
        allowed = [option for option in options if not option['disabled']]
        original = _iso_current(camera)
        with guide.step('Open ISO from the physical selector'):
            open_picker()
        with guide.step('Cancel a change to ISO'):
            _focus_popup_option(camera, next(opt['key'] for opt in allowed if opt['key'] != original))
            _press_camera_contact(camera, 'back')
            _wait_for_shortcut_close(camera)
            assert _iso_current(camera) == original
        selected = allowed[len(allowed) * part // 3:len(allowed) * (part + 1) // 3]
        assert selected
        for option in selected:
            open_picker()
            with guide.step('Apply ' + option['label']):
                apply(option, edit_profile=option['key'] == 28)
        open_picker()
        apply(next(opt for opt in allowed if opt['key'] == original))


def _iso_shortcut_part(part):
    @needs_linked('Focalized_postRecordShortcut')
    @walkthrough(f'The FocalUI ISO shortcut applies choices, part {part + 1}',
                 role='test', feature='focalized_ui')
    def check(camera, guide):
        _check_iso_shortcut(camera, guide, part)
    check.walkthrough_factory = True
    return check


cursor_free_iso_1 = _iso_shortcut_part(0)
cursor_free_iso_2 = _iso_shortcut_part(1)
cursor_free_iso_3 = _iso_shortcut_part(2)


@needs_linked('Focalized_postRecordShortcut')
@walkthrough('The White Balance shortcut previews and adjusts in FocalUI',
             role='test', feature='focalized_ui')
def cursor_free_white_balance(camera, guide):
    from .live_picker import stock_key, wb_keys
    menu = camera.focalized_ui_menu
    symbols = camera.symbols
    settings = stock_setting_ids(camera.catalog.entry['id'])
    setting = settings['UI_SETP_WB']
    red = settings['UI_SETP_WB_TUNING_R']
    blue = settings['UI_SETP_WB_TUNING_B']

    def current(code):
        return guest_call(camera.board, symbols['ui_setting_current_value'], code)

    def open_picker():
        _press_camera_contact(camera, 'left')
        _wait_focalized_ui_page(camera, 'the FocalUI White Balance shortcut',
            lambda p: p.depth == 1 and p.popup_open and not p.editor_open, settle=True)
        seen = menu.observed(camera.board)
        assert seen.live_picker
        return list(seen.option_keys[:seen.options_listed])

    def preview(key, keys):
        _focus_popup_option(camera, key)
        _wait_focalized_ui_page(camera, 'the applied White Balance preview',
            lambda p: p.popup_open and p.popup_current == keys.index(key))
        assert current(setting) == stock_key(key)

    def open_shift():
        _press_camera_contact(camera, 'right')
        _wait_focalized_ui_page(camera, 'the White Balance Shift grid',
                                lambda p: p.popup_open and p.editor_open, settle=True)
        return tuple(menu.observed(camera.board).live_values)

    def move_shift(key, values):
        _press_camera_contact(camera, key)
        _wait_focalized_ui_page(camera, 'the changed White Balance Shift',
            lambda p: p.editor_open and tuple(menu.observed(camera.board).live_values) == values)

    with _fn_assignment(camera, _selector_left_slot(camera), 33), _require_stock_cursor_inactive(camera):
        original = current(setting)
        with guide.step('Open White Balance over live view'):
            keys = open_picker()
        assert keys == wb_keys(camera)
        for key in (key for key in keys if key != 1):
            with guide.step(f'Preview and keep White Balance option {key}'):
                preview(key, keys)
                _press_camera_contact(camera, 'back')
                _wait_for_shortcut_close(camera)
                assert current(setting) == stock_key(key)
            open_picker()

        with guide.step('Cancel one shift and apply another'):
            preview(0, keys)
            initial = open_shift()
            initial_native = current(red), current(blue)
            forwards = initial[0] < 9
            move = 'right' if forwards else 'left'
            undo = 'left' if forwards else 'right'
            changed = initial[0] + (1 if forwards else -1), initial[1]
            move_shift(move, changed)
            _press_camera_contact(camera, 'back')
            _wait_focalized_ui_page(camera, 'the wheel after canceling White Balance Shift',
                                    lambda p: p.popup_open and not p.editor_open, settle=True)
            assert (current(red), current(blue)) == initial_native
            assert open_shift() == initial
            move_shift(move, changed)
            _press_camera_contact(camera, 'ok')
            _wait_for_shortcut_close(camera)
            assert current(red) != initial_native[0] and current(blue) == initial_native[1]
            open_picker()
            assert open_shift() == changed
            move_shift(undo, initial)
            _press_camera_contact(camera, 'ok')
            _wait_for_shortcut_close(camera)
            assert (current(red), current(blue)) == initial_native

        with guide.step('Enter and cancel Custom White Balance'):
            open_picker()
            _focus_popup_option(camera, 1)
            _press_camera_contact(camera, 'ok')
            _wait_focalized_ui_page(camera, 'the FocalUI Custom White Balance measurement screen',
                lambda p: _page_title(p) == 'CUSTOM WHITE BALANCE'
                    and camera.render_probe()['current_page'] == CWB_SCENE)
            _press_camera_contact(camera, 'back')
            _wait_focalized_ui_page(camera, 'the standalone White Balance wheel after cancel',
                lambda p: p.depth == 1 and p.popup_open and p.popup_focused == keys.index(1),
                settle=True)
            preview(original, keys)
            _press_camera_contact(camera, 'left')
            _wait_for_shortcut_close(camera)
            assert current(setting) == original


@needs_linked('Focalized_postRecordShortcut', 'Focalized_whiteBalancePicker_x70_110')
@walkthrough('White Balance temperature and shift stay in FocalUI',
             role='test', feature='focalized_ui')
def cursor_free_white_balance_temperature(camera, guide):
    from decomp.mods.lib.resources.stock_choices import catalog
    from .live_picker import wb_keys

    mode_count = len(wb_keys(camera))

    target = camera.catalog.entry['id']
    menu = camera.focalized_ui_menu
    settings = stock_setting_ids(target)
    wb, kelvin, red, blue = (settings[f'UI_SETP_{name}'] for name in
                             ('WB', 'WB_KELVIN', 'WB_TUNING_R', 'WB_TUNING_B'))
    values = next(action['values'] for action in catalog(target) if action['id'] == 'wb_kelvin')
    labels = {option['key']: option['text'] for option in values}

    def current(code):
        return guest_call(camera.board, camera.symbols['ui_setting_current_value'], code)

    def wheel(count):
        return _wait_focalized_ui_page(camera, f'the FocalUI wheel with {count} choices',
            lambda p: p.popup_open and not p.editor_open
                and menu.observed(camera.board).live_count == count, settle=True)

    def temperature():
        _press_camera_contact(camera, 'ok')
        wheel(len(labels))
        seen = menu.observed(camera.board)
        assert list(seen.option_keys[:seen.options_listed]) == list(labels)
        assert all(seen.option_allowed[:seen.options_listed])
        assert seen.live_current == list(labels).index(current(kelvin))
        assert _page_text(seen.live_name.utf8) == labels[current(kelvin)]
        if seen.live_current == 0:
            assert abs(seen.live_scroll) <= 1, seen.live_scroll

    def focus_temperature(key):
        assert _focus_popup_option(camera, key) == labels[key]
        _wait_focalized_ui_page(camera, 'the camera applies the Kelvin preview',
            lambda p: p.popup_open and p.popup_current == list(labels).index(key), settle=True)
        assert (current(wb), current(kelvin)) == (3, key)

    def shift():
        _press_camera_contact(camera, 'ok')
        _wait_focalized_ui_page(camera, 'White Balance Shift after selecting a temperature',
                                lambda p: p.editor_open, settle=True)
        return tuple(menu.observed(camera.board).live_values)

    def move_shift(key, values):
        _press_camera_contact(camera, key)
        _wait_focalized_ui_page(camera, 'the live Kelvin shift changes',
            lambda p: p.editor_open and tuple(menu.observed(camera.board).live_values) == values,
            settle=True)

    with _fn_assignment(camera, _selector_left_slot(camera), 33), _require_stock_cursor_inactive(camera):
        original = current(wb), current(kelvin)
        _press_camera_contact(camera, 'left')
        wheel(mode_count)
        _focus_popup_option(camera, 3)
        wheel(mode_count)
        with guide.step('Open the camera’s 31 color temperatures'):
            temperature()
        adjacent = original[1] + (1 if original[1] < len(labels) - 1 else -1)
        with guide.step(f'Preview {labels[adjacent]} K and return to White Balance'):
            focus_temperature(adjacent)
            _press_camera_contact(camera, 'back')
            wheel(mode_count)
            assert current(kelvin) == adjacent
            temperature()

        with guide.step('Cancel a Kelvin shift, then apply and restore one'):
            opening = shift()
            native = current(red), current(blue)
            forward = opening[0] < 9
            move, undo = ('right', 'left') if forward else ('left', 'right')
            changed = opening[0] + (1 if forward else -1), opening[1]
            move_shift(move, changed)
            _press_camera_contact(camera, 'back')
            wheel(len(labels))
            assert (current(kelvin), current(red), current(blue)) == (adjacent, *native)
            assert shift() == opening
            move_shift(move, changed)
            _press_camera_contact(camera, 'ok')
            _wait_for_shortcut_close(camera)
            assert (current(wb), current(kelvin)) == (3, adjacent)
            assert current(red) != native[0] and current(blue) == native[1]

            _press_camera_contact(camera, 'left')
            wheel(mode_count)
            temperature()
            assert shift() == changed
            move_shift(undo, opening)
            _press_camera_contact(camera, 'back')
            wheel(len(labels))
            assert shift() == changed
            move_shift(undo, opening)
            _press_camera_contact(camera, 'ok')
            _wait_for_shortcut_close(camera)
            assert (current(red), current(blue)) == native

        _press_camera_contact(camera, 'left')
        wheel(mode_count)
        temperature()
        focus_temperature(original[1])
        _press_camera_contact(camera, 'back')
        wheel(mode_count)
        _focus_popup_option(camera, original[0])
        _press_camera_contact(camera, 'back')
        _wait_for_shortcut_close(camera)
        assert (current(wb), current(kelvin)) == original

        with guide.step('Return to the Shooting menu from the same Kelvin picker'):
            _press_camera_contact(camera, 'menu')
            page = _wait_focalized_ui_page(camera, 'the Shooting menu', lambda p: p.depth == 1)
            for _ in range(page.item_count):
                if _selected_row(page) == 'WHITE BALANCE':
                    break
                previous = page.focused
                _press_camera_contact(camera, 'down')
                page = _wait_focalized_ui_page(camera, 'the next Shooting row',
                    lambda p: p.focused != previous, settle=True)
            assert _selected_row(page) == 'WHITE BALANCE'
            _press_camera_contact(camera, 'ok')
            wheel(mode_count)
            _focus_popup_option(camera, 3)
            wheel(mode_count)
            temperature()
            shift()
            _press_camera_contact(camera, 'ok')
            _wait_focalized_ui_page(camera, 'White Balance in the Shooting menu',
                lambda p: not p.popup_open and _selected_row(p) == 'WHITE BALANCE', settle=True)
            assert current(kelvin) == original[1]
            _press_camera_contact(camera, 'ok')
            wheel(mode_count)
            _focus_popup_option(camera, original[0])
            _press_camera_contact(camera, 'back')
            _wait_focalized_ui_page(camera, 'the Shooting menu after restoring White Balance',
                lambda p: not p.popup_open, settle=True)
            _press_camera_contact(camera, 'back')
            _wait_for_shortcut_close(camera)
            assert (current(wb), current(kelvin)) == original


@needs_linked('Focalized_postRecordShortcut')
@walkthrough('Selector Left applies the self-timer through FocalUI', role='test', feature='focalized_ui')
def cursor_free_selftimer(camera, guide):
    # The X-E2 defaults selector Left (Fn4) to Film Simulation.
    assignment = (_fn_assignment(camera, 3, 20) if camera.catalog.entry['id'] == 'xe2-411'
                  else nullcontext())
    with assignment:
        _check_value_shortcut(camera, guide, 'left', 'UI_SETP_SELFTIMER', [1, 0, 2],
                              0x164, {1: 2, 0: 1, 2: 0})
    with guide.step('Return to live view after testing the self-timer'):
        assert camera.focalized_ui_menu.closed(camera.board)


@needs_linked('Focalized_postRecordShortcut')
@card_files(FILM_FILES)
@walkthrough('Selector Left previews and applies Film Simulation through FocalUI',
             role='test', feature='focalized_ui')
def cursor_free_film_simulation(camera, guide):
    from tools.walkthroughs.films.catalog import CARD_IDS, catalog
    from tools.walkthroughs.films.observe import wait_loaded

    target = camera.catalog.entry['id']
    setting = stock_setting_ids(target)['UI_SETP_FILM_SIM']
    menu = camera.focalized_ui_menu
    available = {row['name'] for row in camera.inventory.manifest['availability']
                 if row['available']}
    cards = 'card-films' in available
    if cards:
        wait_loaded(camera, CARD_IDS)
    films = catalog(camera).picker if available & {'film-sims', 'card-films'} else ()
    # The X70 defaults selector Left (Fn3) to Self-Timer.
    assignment = _fn_assignment(camera, 2, 8) if target == 'x70-110' else nullcontext()

    def current():
        return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)

    def open_picker(expected):
        _press_camera_contact(camera, 'left')
        _wait_focalized_ui_page(camera, 'the standalone Film Simulation wheel',
                                lambda p: p.depth == 1 and p.popup_open)
        seen = menu.observed(camera.board)
        keys = list(seen.option_keys[:seen.options_listed])
        assert seen.live_picker and seen.picker_current == expected
        if films:
            assert keys == [film.key for film in films], keys
        return keys

    def preview(key, keys):
        _focus_popup_option(camera, key)
        index = keys.index(key)
        _wait_focalized_ui_page(camera, f'preview film {key}',
                                lambda p: p.popup_open and p.popup_current == index)
        assert current() == key

    def close_picker(button, expected):
        _press_camera_contact(camera, button)
        _wait_for_shortcut_close(camera)
        assert current() == expected

    with assignment, _require_stock_cursor_inactive(camera):
        original = current()
        with guide.step('Preview another film and cancel'):
            keys = open_picker(original)
            alternate = keys[(keys.index(original) + 1) % len(keys)]
            preview(alternate, keys)
            close_picker('back', original)
        with guide.step('Apply a card film' if cards else 'Apply another film'):
            keys = open_picker(original)
            selected = next(film.key for film in films if film.slug.startswith('card_')) if cards else alternate
            preview(selected, keys)
            close_picker('ok', selected)
        with guide.step('Reopen with the applied film selected'):
            open_picker(selected)
            close_picker('back', selected)


@needs_linked('FM_QFn_openDirectPicker', 'shape_guide')
@card_files({'FUJIMOD/SETTINGS.JSN':
             b'{"controls":{"function":{"selector_left":"framing_guideline"}}}\n'})
@walkthrough('A mod assigned to Fn previews and applies in FocalUI',
             role='test', feature='focalized_ui')
def cursor_free_assigned_fn(camera, guide):
    menu = camera.focalized_ui_menu
    qfn_session = camera.inventory.qfn['session']
    choices = ('NONE', 'GRID 9', 'GRID 24', 'HD FRAMING', 'GOLDEN RATIO',
               'GOLDEN SPIRAL - BOTTOM LEFT', 'GOLDEN SPIRAL - BOTTOM RIGHT',
               'GOLDEN SPIRAL - TOP LEFT', 'GOLDEN SPIRAL - TOP RIGHT', 'DYNAMIC SYMMETRY')

    def read_picker():
        page = _wait_focalized_ui_page(camera, 'the FocalUI Framing Guideline shortcut',
                                      lambda p: p.popup_open and _page_title(p) == 'FRAMING GUIDELINE',
                                      settle=True)
        seen = menu.observed(camera.board)
        assert page.depth == 1 and seen.live_picker and camera.word(qfn_session)
        assert list(seen.option_keys[:seen.options_listed]) == list(range(len(choices)))
        return seen.picker_current

    def open_picker():
        _press_camera_contact(camera, 'left')
        return read_picker()

    def preview(choice):
        assert _focus_popup_option(camera, choice) == choices[choice]
        _wait_focalized_ui_page(camera, f'{choices[choice]} preview',
                                lambda p: p.popup_open and p.popup_current == choice)

    def close_picker(button):
        _press_camera_contact(camera, button)
        camera.wait_until(lambda: menu.closed(camera.board) and not camera.word(qfn_session)
                          and camera.shooting_display(),
                          'the Fn shortcut returns to live view', seconds=6, track_frames=False)
        assert not camera.menu_is_open()

    with _require_stock_cursor_inactive(camera):
        original = open_picker()
        committed = camera.word('shape_guide')
        alternate = 5 if original == 4 else 4
        with guide.step(f'Preview {choices[alternate]} over live view'):
            preview(alternate)
            assert camera.word('shape_guide') == committed
        close_picker('back')
        assert camera.word('shape_guide') == committed

        previous = original
        for choice in [key for key in range(len(choices)) if key != original] + [original]:
            with guide.step(f'Apply {choices[choice]} and reopen Fn'):
                assert open_picker() == previous
                preview(choice)
                close_picker('ok')
                if choice >= 4:
                    assert camera.word('shape_guide') == choice
                previous = choice
        assert open_picker() == original
        close_picker('back')
        with guide.step('Open the same chooser through the control binding API'):
            slot = 2 if camera.catalog.entry['id'] == 'x70-110' else 3
            binding = camera.word(camera.symbols['assigned'] + 4 * slot)
            assert binding
            assert guest_call(camera.board, camera.symbols['x70_qfn_open_picker'], binding, 0) == 0
            assert read_picker() == original
        close_picker('back')


@needs_linked('Focalized_postRecordShortcut')
@walkthrough('Selector Right applies Flash Mode through FocalUI', role='test', feature='focalized_ui')
def cursor_free_flash_mode(camera, guide):
    keys = {'x70-110': [0, 5, 1, 4, 3, 6, 9, 10, 2],
            'xe2-411': [0, 5, 1, 4, 3, 6, 7, 8, 9, 2]}[camera.catalog.entry['id']]
    _check_value_shortcut(camera, guide, 'right', 'UI_SETP_FLASH', keys, 0x18, None)
    with guide.step('Return to live view after testing Flash Mode'):
        assert camera.focalized_ui_menu.closed(camera.board)


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}'})
@walkthrough('Explore the sections of the shooting menu', role='test', feature='focalized_ui')
def sections(camera, guide):
    with guide.step('Open SHOOTING MENU in P', hold=0.05):
        _set_program_ae(camera)
        page = _shooting_page(camera)
        _capture(camera, guide, 'shooting-top')
        default, labels = _inventory(camera, page)
        assert _selected_row(page) == labels[0]

    # LENS SETTING rows differ by body; open the first one this body has.
    lens, = (next(row for row in rows if row in labels)
             for heading, rows in _sections(camera) if heading == 'LENS SETTING')
    for label in ('IMAGE SIZE', 'ISO', 'FILM SIMULATION', 'HIDE FILM SIMULATION', 'HALATION',
                  'AUTOFOCUS SETTING', lens, 'SELF-TIMER',
                  'FLASH SET-UP', 'MOVIE SET-UP'):
        with guide.step(f'Open {label} and return to its row', hold=0.05):
            page = _open_and_back(camera, page, labels, label)
            capture = {'ISO': 'title', 'FILM SIMULATION': 'processing', 'HALATION': 'middle',
                       'AUTOFOCUS SETTING': 'focus', 'MOVIE SET-UP': 'bottom'}.get(label)
            if capture:
                _capture(camera, guide, f'shooting-{capture}')

    with guide.step('Select AE BKT and open its settings', hold=0.05):
        _choose_ae_bkt(camera)
        page = _shooting_page(camera)
        bracket = _rows(camera, page)
        assert bracket[2:] == default
        assert tuple(_page_text(_app_row(camera, i).label.utf8) for i in (0, 1)) == (
            'AE BKT', 'AE BKT SETTING')
        labels = ('AE BKT SETTING', *labels)
        page = _open_and_back(camera, page, labels, 'AE BKT SETTING')
        _capture(camera, guide, 'shooting-bracket')

    with guide.step('Select ACROS and show MONOCHROMATIC COLOR', hold=0.05):
        page = _dial_to(camera, page, labels, 'FILM SIMULATION')
        page = _press(camera, 'ok', 'the film picker', predicate=lambda current: current.popup_open)
        from tools.walkthroughs.films.catalog import KNOWN_BUILTINS
        acros_key, = (film.key for film in KNOWN_BUILTINS if film.slug == 'acros')
        seen = camera.focalized_ui_menu.observed(camera.board)
        acros, = (index for index in range(seen.options_listed)
                  if seen.option_keys[index] == acros_key)
        assert _popup_label(camera, acros) == 'ACROS'
        if acros != page.popup_focused:
            camera.turn_control('command_control', acros - page.popup_focused)
            _wait_focalized_ui_page(camera, 'ACROS focused in the film picker',
                lambda current: current.popup_open and current.popup_focused == acros, settle=True)
        page = _press(camera, 'ok', 'ACROS applied',
                      predicate=lambda current: not current.popup_open)
        monochrome = _rows(camera, page)
        color = page.focused + 1
        assert monochrome[:color] + monochrome[color + 1:] == bracket
        assert _page_text(_app_row(camera, color).label.utf8) == 'MONOCHROMATIC COLOR'
        _capture(camera, guide, 'shooting-monochrome')


def _selectable_labels(camera, page):
    rows = [_app_row(camera, index) for index in range(page.item_count)]
    return tuple(_page_text(row.label.utf8) for row in rows if not row.disabled)


MIC_LEVELS = ('3', '2', '1', '0')


def _mic_level_row(camera, page, labels):
    """MIC LEVEL ADJUSTMENT focused on MOVIE SET-UP: its shown value, and the
    level the setting holds."""
    page = _dial_to(camera, page, labels, 'MIC LEVEL ADJUSTMENT', settle=True)
    setting = stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_MIC_LEVEL']
    return page, _page_text(_app_row(camera, page.focused).value.utf8), _setting_value(camera, setting)


@walkthrough('MIC LEVEL ADJUSTMENT shows the level it holds', role='test', feature='focalized_ui')
def mic_level_value(camera, guide):
    with guide.step('Open MOVIE SET-UP and focus MIC LEVEL ADJUSTMENT', hold=0.05):
        page = _shooting_page(camera)
        page = _dial_to(camera, page, _selectable_labels(camera, page), 'MOVIE SET-UP')
        page = _press_focalized_ui(
            camera, 'ok', 'MOVIE SET-UP opens',
            predicate=lambda current: _page_title(current) == 'MOVIE SET-UP' and not current.popup_open,
            settle=True)
        labels = _selectable_labels(camera, page)
        page, shown, level = _mic_level_row(camera, page, labels)
        _capture(camera, guide, 'mic-level-row')
    with guide.step('Its popup lists 3, 2, 1 and 0, and the row shows the level held', hold=0.05):
        popup = _press_focalized_ui(camera, 'ok', 'MIC LEVEL ADJUSTMENT opens',
                                    predicate=lambda current: current.popup_open, settle=True)
        seen = camera.focalized_ui_menu.observed(camera.board)
        keys = [int(seen.option_keys[index]) for index in range(seen.options_listed)]
        options = tuple(_popup_label(camera, index) for index in range(popup.popup_count))
        assert options == MIC_LEVELS, options
        assert keys[popup.popup_current] == level, (keys, popup.popup_current, level)
        assert shown == options[popup.popup_current], (shown, options, popup.popup_current)
        original = popup.popup_current
    # Every level, ending on the one the camera held.
    for index in [*(i for i in range(len(options)) if i != original), original]:
        with guide.step(f'Apply MIC LEVEL ADJUSTMENT {options[index]}', hold=0.05):
            if not popup.popup_open:
                popup = _press_focalized_ui(camera, 'ok', 'MIC LEVEL ADJUSTMENT opens',
                                    predicate=lambda current: current.popup_open, settle=True)
            _move_popup_to(camera, index)
            popup = page = _press_focalized_ui(
                camera, 'ok', f'MIC LEVEL ADJUSTMENT {options[index]} applied',
                predicate=lambda current: _page_title(current) == 'MOVIE SET-UP' and not current.popup_open,
                settle=True)
            page, shown, level = _mic_level_row(camera, page, labels)
            assert level == keys[index], (options[index], level, keys)
            assert shown == options[index], (shown, options[index])
            if index == 0:
                _capture(camera, guide, 'mic-level-applied')


def _setup_child(camera, page, labels, name):
    page = _dial_to(camera, page, labels, name)
    return _press_focalized_ui(
        camera, 'ok', f'{name} opens',
        predicate=lambda current: _page_title(current) == name and not current.popup_open,
        settle=True)


def _change_value(camera, page):
    title = _page_title(page)
    label = _selected_row(page)
    previous = _page_text(page.focused_value.utf8)
    seen = camera.focalized_ui_menu.observed(camera.board)
    assert seen is not None
    if seen.row_status[page.focused] & ROW_TOGGLE:
        return _press_focalized_ui(
            camera, 'ok', f'{label} changes',
            predicate=lambda current: _page_title(current) == title and
                _page_text(current.focused_value.utf8) != previous, settle=True)
    popup = _press_focalized_ui(camera, 'ok', f'{label} opens',
                               predicate=lambda current: current.popup_open, settle=True)
    alternate = (popup.popup_current + 1) % popup.popup_count
    assert alternate != popup.popup_current
    _move_popup_to(camera, alternate)
    page = _press_focalized_ui(
        camera, 'ok', f'{label} changes',
        predicate=lambda current: _page_title(current) == title and not current.popup_open,
        settle=True)
    assert _selected_row(page) == label
    if _page_text(_app_row(camera, page.focused).value.utf8) != previous:
        return page
    # Some stock settings show their current value only in the picker.
    popup = _press(camera, 'ok', f'{label} reopens', predicate=lambda current: current.popup_open)
    assert popup.popup_current == alternate, (label, popup.popup_current, alternate)
    return _press(camera, 'back', f'{label} regains focus',
                  predicate=lambda current: not current.popup_open and _page_title(current) == title)


@walkthrough('Change settings from their SET-UP pages', role='test', feature='focalized_ui')
def setup_links(camera, guide):
    with guide.step('Open SET-UP', hold=0.05):
        _set_program_ae(camera)
        _shooting_page(camera)
        _press_focalized_ui(camera, 'left', 'shooting tab rail')
        _move_to_tab(camera, 'SHOOTING MENU', SETUP_TAB)
        setup = _enter_focalized_ui_tab(camera, SETUP_TAB, 'SET-UP')
        roots = _selectable_labels(camera, setup)
        assert roots.count("HDMI OUTPUT") == 1, roots
    from fujimod.emulator.catalog import resolve_firmware
    controls = resolve_firmware(camera.catalog.firmware_id)['physical_controls']['controls']
    ring = ('CONTROL RING SETTING',) if 'control_ring' in controls else ()
    # The AF-L button's row is AF-L BUTTON FUNCTION on a body with that button.
    names = import_module('decomp.mods.menu-order.generate').focalized_labels(camera.catalog.firmware_id)
    locks = (names['AE_AF_LOCK_MODE'], names['AE_AF_LOCK_BUTTON'])
    pages = (
        ('BUTTON/DIAL SETTING', (*locks, *ring)),
        ('SCREEN SET-UP', ('HUD LAYOUT', 'HIDE FEATURES')),
        ('SAVE DATA SET-UP', ('RECIPE IN EXIF',)),
    )
    for name, links in pages:
        with guide.step(f'Open {name}', hold=0.05):
            page = _setup_child(camera, setup, roots, name)
            labels = _selectable_labels(camera, page)
            assert labels[-len(links):] == links, (name, labels)
            assert all(labels.count(link) == 1 for link in links), (name, labels)
        for link in links:
            with guide.step(f'Change one value in {link}', hold=0.05):
                page = _dial_to(camera, page, labels, link)
                if link == 'HIDE FEATURES':
                    page = _press_focalized_ui(
                        camera, 'ok', 'HIDE FEATURES opens',
                        predicate=lambda current: _page_title(current) == link, settle=True)
                    feature = 'RECIPE IN EXIF'
                    page = _dial_to(camera, page, _selectable_labels(camera, page), feature)
                    page = _change_value(camera, page)
                    _change_value(camera, page)
                    page = _press_focalized_ui(
                        camera, 'back', 'SCREEN SET-UP restores HIDE FEATURES focus',
                        predicate=lambda current: _page_title(current) == name and
                            _selected_row(current) == link, settle=True)
                else:
                    page = _change_value(camera, page)
        setup = _press_focalized_ui(
            camera, 'back', f'SET-UP restores {name} focus',
            predicate=lambda current: _page_title(current) == 'SET-UP' and
                _selected_row(current) == name, settle=True)


@walkthrough('Open moved settings by their menu references', role='test', feature='focalized_ui')
def moved_references(camera, guide):
    cases = (
        ('halation_item', 'HALATION', 'SHOOTING MENU', 'HALATION'),
        ('halation_strength_item', 'STRENGTH', 'HALATION', None),
        ('ae_af_lock_mode_item', 'AE/AF-LOCK MODE', 'BUTTON/DIAL SETTING', None),
        ('recipe_exif_item', 'RECIPE IN EXIF', 'SAVE DATA SET-UP', None),
        ('hide_films_item', 'HIDE FILM SIMULATION', 'SHOOTING MENU', 'HIDE FILM SIMULATION'),
        ('fm_features_shooting_row', 'HIDE FEATURES', 'SCREEN SET-UP', 'HIDE FEATURES'),
    )
    for record, label, parent, child in cases:
        reference = ref(menu=record)
        with guide.step(f'Choose {label} in {parent}'):
            camera.select_menu_item(reference)
            page = camera.focalized_ui_menu.snapshot(camera.board)
            assert _page_title(page) == parent and _selected_row(page) == label
            entry = camera.menu_reference(reference)
            assert entry.name == label and entry.ancestors[-1].name == parent, entry
            if record != 'fm_features_shooting_row':
                menu = camera.menu()
                assert menu['selected_item']['menu_item'] == camera.symbols[record], menu['selected_item']
        with guide.step(f'Open {label}'):
            camera.open_menu_item(reference)
            page = camera.focalized_ui_menu.snapshot(camera.board)
            if child is None:
                assert page.popup_open
            else:
                assert _page_title(page) == child


RECIPES_FEATURE_KEY = 270


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"mods":{"hidden":[%d]}}' % RECIPES_FEATURE_KEY})
@walkthrough('Open the stock CUSTOM SETTING rows with CUSTOM SETTINGS hidden',
             role='test', feature='focalized_ui')
def stock_custom_settings(camera, guide):
    labels = ('SELECT CUSTOM SETTING', 'EDIT/SAVE CUSTOM SETTING')
    with guide.step('Open SHOOTING MENU', hold=0.05):
        page = _shooting_page(camera)
        rows = _selectable_labels(camera, page)
        first = rows.index(labels[0])
        assert rows[first:first + 2] == labels, rows
    for label in labels:
        with guide.step(f'Open {label} and return to its row', hold=0.05):
            page = _focus(camera, page, label)
            index = page.focused
            _press(camera, 'ok', f'{label} opens',
                   predicate=lambda current: current.popup_open or _page_title(current) != 'SHOOTING MENU')
            camera.wait_until(lambda: 'CUSTOM 7' in drawn_texts(camera.board, camera.symbols),
                              f'the CUSTOM list of {label}', seconds=5)
            _capture(camera, guide, 'custom-' + label.split()[0].lower().replace('/', '-'))
            page = _press(camera, 'back', f'{label} regains focus',
                          predicate=lambda current: not current.popup_open and
                          _page_title(current) == 'SHOOTING MENU' and current.focused == index)
