"""MENU STYLE startup restore and Focalized UI style switching through native input.

Choosing each linked style is lib-menu-setup's menu_style guide."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import spare_scratch
from tools.walkthroughs.applicability import needs, needs_capability, needs_linked
from tools.walkthroughs.fixtures import card_files, settings_loaded
from tools.walkthroughs.menu_style import (
    ITEM, SETTINGS, LABELS, assert_owner, choices, choose, reopen,
)
from tools.walkthroughs.navigation import menu_key, select_value
from tools.focalized_ui.host_status import host_word
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive


@needs(ITEM, 'STOCK')
@card_files({SETTINGS: b'{"menu":{"style":"stock","theme":"x100vi"}}'})
@walkthrough('Restore STOCK while ignoring a removed menu key', role='test')
def restored_stock(camera, guide):
    settings_loaded(camera, 'x70_menu_settings')
    camera.press('menu', navigation=True)
    with guide.step('Saved MENU STYLE opens STOCK at startup'):
        assert camera.word('x70_menu_style_selected') == 0
        assert_owner(camera, 0)
    choose(camera, guide, 5)
    reopen(camera, guide, 5)


def _closed_over_live_view(camera):
    return (camera.focalized_ui_menu.closed(camera.board) and
            camera.render_probe()['ui_mode'] == camera.catalog.modes['record'])


@needs_linked('x70_menu_style_focalized_only')
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@walkthrough('FocalUI remains the only menu style with old stock preferences', role='test')
def focalized_only(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from .hero import _wait_focalized_ui_page

    style = 'x70_menu_style_selected'
    with _require_stock_cursor_inactive(camera):
        assert camera.word(style) == 5
        item = camera.inventory.items[camera.symbols['menu_style_item']]
        assert item['choice_count'] == 1 and item['surfaces'] == []
        guest_call(camera.board, camera.symbols['x70_menu_style_set'], 0)
        assert camera.word(style) == 5

        _press_camera_contact(camera, 'menu')
        _wait_focalized_ui_page(camera, 'FocalUI after restoring the saved file',
                                lambda page: page.depth == 1)
        if camera.catalog.entry['id'] == 'x70-110':
            _press_side_fn(camera, guide)
        else:
            guest_call(camera.board, camera.symbols['Focalized_requestStyle'])
        end = camera.board.virtual_ticks + 2_400_000
        camera.wait_until(lambda: camera.board.virtual_ticks >= end, 'style switch processing',
                          until_tick=end, seconds=1, track_frames=False)
        assert camera.word(style) == 5
        assert camera.focalized_ui_menu.open(camera.board)
        assert camera.focalized_ui_display.owns_display(camera.board)
        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: _closed_over_live_view(camera),
                          'live view after FocalUI closes', seconds=4, track_frames=False)
        with guide.step('Live view follows the FocalUI menu'):
            assert camera.word(style) == 5


@needs_linked('x70_menu_style_focalized_only')
@walkthrough('FocalUI refuses direct stock cursor opens', role='test')
def refuses_native_cursor_open(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from .hero import _wait_focalized_ui_page

    override = next(row for row in camera.inventory.manifest['overrides']
                    if row['name'] == 'menu_cursor_dispatch_and_refresh')
    entry = int(override['stock'], 16)
    roots = camera.symbols['menu_tree_roots']
    active = camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']
    roles = (1, 0x37, 0x80, 0x85, 0x96, 0xad)

    def refused():
        for role in roles:
            assert camera.word(roots + 4 * role), role
            assert guest_call(camera.board, entry, 1, role, 1, 0) == 0, role
            assert camera.word(active) == 0, role

    with _require_stock_cursor_inactive(camera):
        camera.wait_until(lambda: _closed_over_live_view(camera),
                          'live view before direct stock opens', seconds=6, track_frames=False)
        with guide.step('Refuse stock opens from live view'):
            refused()
            assert _closed_over_live_view(camera)

        _press_camera_contact(camera, 'menu')
        before = _wait_focalized_ui_page(camera, 'the FocalUI shooting list',
                                        lambda page: page.depth == 1)
        with guide.step('Refuse stock opens while FocalUI owns MENU'):
            refused()
            after = _wait_focalized_ui_page(camera, 'the same FocalUI list',
                                           lambda page: page.depth == 1)
            assert after.focused == before.focused and after.tab == before.tab

        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: _closed_over_live_view(camera),
                          'live view after FocalUI closes', seconds=4, track_frames=False)


@needs_capability('viewfinder')
@needs_linked('x70_menu_style_focalized_only', 'FM_FocalHost_outputIsStocks')
@walkthrough('MENU and Back work in the viewfinder and on the LCD', role='test')
def viewfinder_stock_menu(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from .hero import _wait_focalized_ui_page

    def guest(name, *args):
        return guest_call(camera.board, camera.symbols[name], *args)

    # The same callback as the stock USB debug command drives the eye sensor.
    debug_callback = camera.catalog.stock_symbols()['usb_debug_event_name_callback']
    scratch = spare_scratch.reserve(camera, 16)
    assert scratch

    def eye_sensor(value):
        camera.board.write_memory(scratch, b'EYE_SEN\0' + value + b'\0', 0)
        guest_call(camera.board, debug_callback, scratch, scratch + 8, 0)

    def output_is_stock():
        return bool(guest('FM_FocalHost_outputIsStocks'))

    updates = camera.symbols['ov48b_updates']
    # ov48b_update_state in ui/render/ov48b_state.h groups the output request
    # and its busy flag after the previous state at 0x4bd0.
    requested_output = updates + 0x4bd4
    output_busy = updates + 0x4be0
    cursor = camera.catalog.cursor_address(camera.symbols)
    active = cursor + camera.inventory.menu['cursor_active']

    def stock_menu_open():
        return bool(camera.board.read_memory(active, 1, 0)[0])

    try:
        camera.return_to_shooting()
        assert not output_is_stock()
        eye_sensor(b'ON')
        camera.wait_until(lambda: camera.word(requested_output) in (1, 2)
                          and not camera.word(output_busy), 'stock viewfinder output',
                          seconds=5, track_frames=False)
        assert output_is_stock()
        _press_camera_contact(camera, 'menu')
        camera.wait_until(stock_menu_open, 'stock viewfinder menu',
                          seconds=5, track_frames=False)
        assert camera.focalized_ui_menu.closed(camera.board)
        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: not stock_menu_open(), 'stock viewfinder menu closes',
                          seconds=5, track_frames=False)
    finally:
        eye_sensor(b'OFF')
        spare_scratch.release(camera, scratch)

    camera.wait_until(lambda: camera.word(requested_output) == 0
                      and not camera.word(output_busy), 'LCD output resumes',
                      seconds=5, track_frames=False)
    _press_camera_contact(camera, 'menu')
    _wait_focalized_ui_page(camera, 'FocalUI menu on the LCD', lambda page: page.depth == 1)
    with guide.step('The LCD resumes FocalUI after closing the viewfinder menu'):
        assert not stock_menu_open()


@needs_linked('x70_menu_style_focalized_only', 'Focalized_sessionShowStockOption',
              'Focalized_sessionStockHandoff')
@walkthrough("A choice FocalUI draws stays out of stock's menu", role='test')
def keeps_choice_in_focalui(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.call_trace import CallTrace
    from .hero import IMAGE_QUALITY, _focus_stock_row, _wait_focalized_ui_page

    with _require_stock_cursor_inactive(camera):
        _press_camera_contact(camera, 'menu')
        _wait_focalized_ui_page(camera, 'the Shooting menu', lambda page: page.depth == 1)
        before = _focus_stock_row(camera, 'SHOOTING MENU', 'IMAGE QUALITY', IMAGE_QUALITY)
        row = camera.focalized_ui_menu.observed(camera.board).focused

        with guide.step("Keep a choice FocalUI draws out of stock's menu"):
            handoff = camera.symbols['Focalized_sessionStockHandoff']
            with CallTrace(camera, {'stock handoff': handoff}) as trace:
                show_option = camera.symbols['Focalized_sessionShowStockOption']
                assert guest_call(camera.board, show_option, row, 0) == 0
                camera.advance(2_400_000)
            assert not trace.calls, trace.report()
            assert camera.focalized_ui_display.owns_display(camera.board)
            assert camera.word('Focalized_sessionPhase') == 2
            after = _wait_focalized_ui_page(camera, 'the same Shooting list',
                                           lambda page: page.depth == 1)
            assert (after.focused, after.tab) == (before.focused, before.tab)

        with guide.step('Open the same row in FocalUI'):
            _press_camera_contact(camera, 'ok')
            _wait_focalized_ui_page(camera, 'FocalUI Image Quality choices',
                                    lambda page: page.popup_open)


def _native_position(camera):
    menu = camera.menu()
    row = menu['selected_item']
    return (menu['pointer'], row['value'], row['child_pointer'])


# Only the front side button (KEY_FUNCTION2) switches styles in menus; the
# top Fn button keeps stock's behavior.
SIDE_FN = 'control_ring_options_button'
LEGEND = 'Press side fn button to toggle FUJIMOD menu style'  # MENU STYLE's choice_description


def _press_side_fn(camera, guide):
    with guide.action(capture=False):
        camera.set_input(SIDE_FN, 'pressed', edge=True)
        camera.set_input(SIDE_FN, 'released', edge=False)


def _settled(camera):
    return (host_word(camera, 'requested') == host_word(camera, 'laid_out')
            == host_word(camera, 'presented') and not camera.word('FM_FocalHost_animationRunning'))


def _press_style(camera, guide, style):
    presented = host_word(camera, 'presented')
    _press_side_fn(camera, guide)
    try:
        camera.wait_until(lambda: camera.word('x70_menu_style_selected') == style
                          and (camera.focalized_ui_menu.open(camera.board)
                               or camera.focalized_ui_menu.native_q(camera.board)) == (style == 5)
                          and (style == 5 or camera.focalized_ui_menu.closed(camera.board))
                          and (style == 5 or camera.menu_is_open())
                          and (style != 5 or (
                              host_word(camera, 'presented') != presented
                              and _settled(camera))),
                          'MENU STYLE handoff', seconds=15, track_frames=False)
    except Exception:
        guide.report['toggle_state'] = {name: camera.word(name) for name in (
            'x70_menu_style_selected', 'Focalized_sessionPhase', 'session_error')}
        guide.report['toggle_native_menu'] = camera.menu()
        raise


def _popup_geometry(camera, expected=None):
    from .hero import _published_snapshot
    page = _published_snapshot(camera)
    menu = camera.menu()
    # Mods add IMAGE QUALITY choices (jpeg-max: ULTRAFINE, ULTRAFINE+RAW), so
    # the count is stock's own list, shown from its top.
    assert page.popup_open and page.popup_count == len(menu['raw_items'])
    assert page.text(page.focused_label) == 'IMAGE QUALITY'
    visible = menu['visible_indices']
    assert visible == list(range(len(visible))), visible
    geometry = {name: float(getattr(page, name)) for name in (
        'popup_left', 'popup_width', 'popup_options_top', 'popup_option_pitch',
        'popup_scroll_offset', 'rows_scroll_offset')}
    if expected is not None:
        for name, value in expected.items():
            assert abs(geometry[name] - value) < .01, (name, geometry, expected)
    return geometry


def _toggle_at_selection(camera, guide, style, expected_popup=None):
    before = _native_position(camera)
    _press_style(camera, guide, style)
    with guide.step(f'Press the side Fn button to switch to {LABELS[style]}'):
        assert_owner(camera, style)
        assert _native_position(camera) == before, (before, camera.menu())
        if expected_popup is not None:
            _popup_geometry(camera, expected_popup)
    assert_owner(camera, style)
    assert _native_position(camera) == before
    return before


def _side_fn_toggle(root, key, submenu, title, *, check_popup=False):
    @needs_capability('control:' + SIDE_FN)
    @needs(ITEM, 'STOCK')
    @walkthrough(title, role='test')
    def verify(camera, guide):
        from fujimod.walkthroughs import ref
        from tools.walkthroughs.menu_style import saved
        item = ref(menu=root, key=key)
        positions = []
        popup = None
        for style in (0, 5):
            try:
                camera.select_menu_item(item)
            except Exception:
                frame = camera.symbols['frame_policy']
                guide.report['record_gate_on_entry_failure'] = {
                    'category1': int.from_bytes(camera.board.read_memory(frame + 0xc4e8, 8, 0), 'little'),
                    'category2': int.from_bytes(camera.board.read_memory(frame + 0xc4f0, 8, 0), 'little'),
                    'd248': camera.word(frame + 0xd248), 'e2a8': camera.word(frame + 0xe2a8),
                }
                raise
            if submenu:
                camera.press('right', navigation=True)
                camera.press('down', navigation=True)
            if check_popup and style == 0:
                popup = _popup_geometry(camera)
                guide.report['native_gl_popup_geometry'] = popup
            positions.append(_toggle_at_selection(camera, guide, style,
                expected_popup=popup if check_popup and style == 5 else None))
            try:
                camera.return_to_shooting()
            except Exception:
                frame = camera.symbols['frame_policy']
                guide.report['record_gate_on_close_failure'] = {
                    'category1': int.from_bytes(camera.board.read_memory(frame + 0xc4e8, 8, 0), 'little'),
                    'category2': int.from_bytes(camera.board.read_memory(frame + 0xc4f0, 8, 0), 'little'),
                    'd248': camera.word(frame + 0xd248), 'e2a8': camera.word(frame + 0xe2a8),
                }
                raise
            saved(camera, style)
        guide.report['side_fn_native_positions'] = positions
    verify.walkthrough_factory = True
    return verify


side_fn_shooting = _side_fn_toggle('ui_shooting_menu_node', 0x8d, False,
                                   'Switch the shooting menu style with the side Fn button')
side_fn_setup = _side_fn_toggle('ui_setup_menu_node', 0x7a, False,
                                'Switch the SET-UP menu style with the side Fn button')
side_fn_submenu = _side_fn_toggle('ui_setup_menu_node', 0x7a, True,
                                  'Switch a nested menu style with the side Fn button')


@needs_capability('control:' + SIDE_FN)
@needs(ITEM, 'STOCK')
@walkthrough('Switch a choice popup style with the side Fn button', role='test')
def side_fn_popup(camera, guide):
    from fujimod.walkthroughs import ref
    from .hero import _setting_value, _published_snapshot
    from tools.walkthroughs.menu_style import saved

    entry = _setting_value(camera, 0x190)
    camera.open_menu_item(ref(menu='ui_shooting_menu_node', key=0x3d))
    camera.press('down', navigation=True)
    popup = _popup_geometry(camera)
    position = _native_position(camera)
    value = _setting_value(camera, 0x190)
    assert position[1] == 1, position  # NORMAL
    guide.report['native_gl_popup_geometry'] = popup
    guide.report['side_fn_popup_choice'] = dict(focused=position[1], current=value)
    for style in (0, 5):
        before = _setting_value(camera, 0x190)
        assert before == value
        _press_style(camera, guide, style)
        with guide.step('Press the side Fn button to switch to ' + LABELS[style]):
            assert_owner(camera, style)
            assert _native_position(camera) == position
            actual = _setting_value(camera, 0x190)
            assert actual == value, (style, value, actual)
            if style == 5:
                _popup_geometry(camera, popup)
                page = _published_snapshot(camera)
                assert page.popup_focused == position[1]
                assert page.popup_current == value
        assert _native_position(camera) == position
        actual = _setting_value(camera, 0x190)
        assert actual == value, (style, value, actual)
    camera.press('back', navigation=True)
    with guide.step('Cancel the preview after switching styles'):
        assert _setting_value(camera, 0x190) == entry
    camera.return_to_shooting()
    saved(camera, 5)


@needs_capability('control:' + SIDE_FN)
@needs(ITEM, 'STOCK')
@walkthrough('Switch styles with the side Fn button from the tab rail', role='test')
def side_fn_rail(camera, guide):
    from fujimod.walkthroughs import ref
    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8d))
    camera.press('left', navigation=True)
    menu = camera.menu()
    assert menu['focus'] == 'tabs'
    root = menu['pointer']
    # The rail's tab showing the row focus left.
    tab = next(index for index, rail in enumerate(camera.focalized_ui_menu.rail_tabs(camera.board))
               if rail.node == root and rail.first_row <= menu['cursor'] < rail.first_row + rail.row_count)
    _press_style(camera, guide, 0)
    with guide.step('The side Fn button keeps the shooting tab in STOCK'):
        assert_owner(camera, 0)
        assert camera.menu()['selected_item']['child_pointer'] == root
        assert camera.menu()['selected_item']['index'] == tab
    _press_style(camera, guide, 5)
    with guide.step('The side Fn button keeps the shooting tab in FUJIMOD'):
        assert_owner(camera, 5)
        assert camera.menu()['focus'] == 'tabs'
        assert camera.menu()['pointer'] == root
    assert_owner(camera, 5)
    camera.return_to_shooting()
    from tools.walkthroughs.menu_style import saved
    saved(camera, 5)


@needs_capability('control:' + SIDE_FN)
@needs(ITEM, 'STOCK')
@walkthrough('Switch Q styles with the side Fn button while preserving the native tile',
             role='test')
def side_fn_q(camera, guide):
    from tools.walkthroughs.menu_style import saved
    for style in (0, 5):
        camera.press('q')
        camera.press('right', navigation=True)
        before = _native_position(camera)
        _press_style(camera, guide, style)
        with guide.step(f'The side Fn button keeps the Q tile in {LABELS[style]}'):
            assert camera.focalized_ui_menu.native_q(camera.board) == (style == 5)
            assert camera.focalized_ui_display.owns_display(camera.board) == (style == 5)
            assert _native_position(camera) == before
        assert _native_position(camera) == before
        camera.return_to_shooting()
        saved(camera, style)


@needs_capability('control:' + SIDE_FN)
@needs(ITEM, 'STOCK')
@walkthrough('The top Fn button no longer switches the menu style', role='test')
def top_fn_keeps_style(camera, guide):
    from fujimod.walkthroughs import ref
    item = ref(menu='ui_setup_menu_node', key=0x7a)
    for style in (5, 0):
        if style == 0:
            _press_style(camera, guide, 0)
        camera.select_menu_item(item)
        before = _native_position(camera)
        camera.press('fn', capture=False)
        if style == 5:
            camera.wait_until(lambda: _settled(camera), 'Focalized UI after Fn',
                              seconds=15, track_frames=False)
        with guide.step(f'Fn keeps {LABELS[style]}'):
            assert camera.word('x70_menu_style_selected') == style
            assert_owner(camera, style)
            assert _native_position(camera) == before, (before, camera.menu())
    _press_style(camera, guide, 5)
    camera.return_to_shooting()
    from tools.walkthroughs.menu_style import saved
    saved(camera, 5)


@needs(ITEM)
@walkthrough('MENU STYLE is a sheet with its side Fn description', role='test')
def legend(camera, guide):
    from tools.focalized_ui.drawn_text import drawn_text_boxes
    from tools.walkthroughs.menu_style import choices
    assert camera.word('x70_menu_style_selected') == 5
    camera.open_menu_item(ITEM)

    def page():
        snapshot = camera.focalized_ui_menu.snapshot(camera.board)
        return snapshot if snapshot is not None and snapshot.popup_open and _settled(camera) else None

    def box(text, left=None):
        """The drawn box of the layer holding this text, or None; with left,
        only a layer spanning the sheet (left to the screen's right edge),
        not the receded page behind it."""
        boxes = [found for shown, found in drawn_text_boxes(camera.board, camera.symbols)
                 if shown == text and (left is None or (found[0] == left and found[2] == 720))]
        assert len(boxes) <= 1, (text, boxes)
        return boxes[0] if boxes else None

    def description_box():
        """The layer whose wrapped lines join to the description, or None."""
        lines = {}
        for shown, found in drawn_text_boxes(camera.board, camera.symbols):
            lines.setdefault(found, []).append(shown)
        boxes = [found for found, shown in lines.items() if ' '.join(shown) == LEGEND]
        assert len(boxes) <= 1, boxes
        return boxes[0] if boxes else None

    def option_above_description(label, focused):
        sheet = page()
        if sheet is None or sheet.popup_focused != focused:
            return None
        option, description = box(label, sheet.popup_left), description_box()
        # Drawn boxes carry a 1 px halo; neighboring rows overlap by it too.
        if option is None or description is None or option[3] > description[1] + 1:
            return None
        return dict(option=option, description=description, left=sheet.popup_left)

    def check(label, focused, step):
        found = {}
        try:
            camera.wait_until(lambda: found.update(seen=option_above_description(label, focused))
                              or found['seen'] is not None,
                              label + ' above the MENU STYLE description', seconds=15,
                              track_frames=False)
        except Exception:
            sheet = camera.focalized_ui_menu.snapshot(camera.board)
            guide.report['sheet_failure'] = dict(
                texts=drawn_text_boxes(camera.board, camera.symbols),
                popup_open=None if sheet is None else sheet.popup_open,
                popup_left=None if sheet is None else sheet.popup_left,
                focused=None if sheet is None else sheet.popup_focused,
                settled=_settled(camera))
            raise
        with guide.step(step):
            sheet = page()
            # The sheet: a window from x 100 to the screen's right edge.
            assert sheet.popup_left == 100, sheet.popup_left
            assert sheet.text(sheet.popup_focused_label) == label
            description = found['seen']['description']
            # The description is part of the window's layout: its bottom band.
            assert description[0] == 100 and description[2] == 720 and description[3] == 480, description
            # All six options fit above it: focusing the last one scrolls nothing.
            assert sheet.popup_scroll_offset == 0, sheet.popup_scroll_offset
        return found['seen']

    guide.report['menu_style_sheet'] = check(
        LABELS[5], 0, 'View the MENU STYLE sheet with its side Fn description')
    offered = choices(camera)
    last = len(offered) - 1
    for _ in range(last):
        camera.press('down', navigation=True)
    guide.report['menu_style_sheet_last'] = check(
        LABELS[offered[-1]], last, 'Focus ' + LABELS[offered[-1]] + ' above the description')
    camera.press('back', navigation=True)
    camera.return_to_shooting()


@needs_linked('x70_menu_style_focalized_only', 'bindings_ring_native')
@walkthrough('The X70 side Fn button opens Control Ring Setting in FocalUI', role='test')
def cursor_free_side_fn_ring(camera, guide):
    from .hero import _wait_focalized_ui_page

    with _require_stock_cursor_inactive(camera):
        with guide.step('Open the control ring options with the physical side button'):
            _press_side_fn(camera, guide)
            _wait_focalized_ui_page(camera, 'the FocalUI ring picker',
                                    lambda page: page.popup_open)
            observed = camera.focalized_ui_menu.observed(camera.board)
            keys = set(observed.option_keys[:observed.options_listed])
            assert {0, 2, 3, 4, 7} <= keys, keys
            assert observed.picker_current == camera.word('bindings_ring_value')

        _press_camera_contact(camera, 'back')
        # Focal's shooting layer owns the display in live view too.
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                          and camera.shooting_display() and not camera.menu_is_open(),
                          'live view after closing the ring picker', seconds=6, track_frames=False)


@needs(ITEM, 'STOCK')
@needs_capability('control:' + SIDE_FN)
@walkthrough('The side Fn button keeps its shooting function outside menus', role='test')
def side_fn_shooting_display(camera, guide):
    style = camera.word('x70_menu_style_selected')
    scene = camera.render_probe()['current_page']
    _press_side_fn(camera, guide)
    camera.wait_until(lambda: camera.render_probe()['current_page'] != scene,
                      "stock's screen for the side Fn button", seconds=4, track_frames=False)
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                      'Focalized UI to leave the stock shooting function', seconds=4,
                      track_frames=False)
    with guide.step('The side Fn button opens its stock function, not another menu style'):
        assert camera.word('x70_menu_style_selected') == style
        assert not camera.focalized_ui_menu.open(camera.board)
        guide.report['side_fn_shooting_page'] = camera.render_probe()['current_page']
    camera.return_to_shooting()
    assert camera.word('x70_menu_style_selected') == style


def _focal_failed(camera):
    """FM_FocalHost_failed(): a failure is latched. FM_FocalDisplayStatus.failure also holds failures
    that are recorded and never latched (OUTPUT_HOLD)."""
    from emulator.testbed.guest_calls import guest_call
    return bool(guest_call(camera.board, camera.symbols['FM_FocalHost_failed']))


def _stock_saved(camera):
    camera.wait_until(lambda: camera.word('x70_menu_style_selected') == 0, 'the saved STOCK style', seconds=15)


# Offset of session.context in struct FM_GLDisplay; the guide checks that losing it failed the display.
EGL_CONTEXT = 36


@needs(ITEM, 'STOCK')
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@walkthrough('DISP/BACK closes the menu after FUJIMOD fails to draw', role='test')
def failed_display_back(camera, guide):
    """The X-E2S lost its EGL context on some boots (2026-12-02): nothing reported the failed
    display, so the next key went to a menu that no longer showed and stock's menu stayed open."""
    _stock_saved(camera)
    camera.open_menu_item(ITEM)
    select_value(camera, choices(camera).index(5))
    position = camera.menu()['pointer']
    context = camera.symbols['FM_FocalRenderer_display'] + EGL_CONTEXT
    assert camera.word(context)
    camera.board.write_memory(context, (4).to_bytes(4, 'little'), 0)
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: camera.word('session_error') == 0xffffffdd  # FM_GL_ERROR_BIND_PIXMAP_SURFACE
                      and camera.word('Focalized_sessionPhase') == 0,
                      'the failed display to return the menu to stock', seconds=3, track_frames=False)
    with guide.step('Stock shows MENU STYLE again after FUJIMOD fails to draw'):
        assert camera.word('x70_menu_style_selected') == 5
        assert camera.menu_is_open() and camera.menu()['pointer'] != position
        assert camera.menu()['selected_item']['value'] == menu_key(camera, 'menu_style_item')
    camera.press('back', navigation=True, capture=False)
    camera.wait_until(lambda: not camera.menu_is_open(), 'DISP/BACK to close the menu', seconds=3,
                      track_frames=False)
    camera.return_to_shooting()


@needs(ITEM, 'STOCK')
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@walkthrough("A display failure leaves stock's menu where it is", role='test')
def failed_display_stock_menu(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    _stock_saved(camera)
    camera.select_menu_item('menu_style_item')
    position = _native_position(camera)
    guest_call(camera.board, camera.symbols['FM_FocalHost_fail'], 0xfffffc18)
    end = camera.board.virtual_ticks + 12_000_000
    camera.wait_until(lambda: camera.board.virtual_ticks >= end, 'a recovery to finish', seconds=5)
    with guide.step('MENU STYLE stays selected'):
        assert camera.menu_is_open() and _native_position(camera) == position
    camera.return_to_shooting()


@needs(ITEM, 'STOCK')
@walkthrough('Choosing a MENU STYLE switches the open menu at once', role='test')
def choose_in_place(camera, guide):
    from tools.walkthroughs.menu_style import choose, saved
    for style in (0, 5):
        presented = host_word(camera, 'presented')
        choose(camera, guide, style, illustrate=False)
        row = camera.menu()['cursor']
        # A key pressed during the handoff still moves the cursor.
        camera.press('down', capture=False)
        try:
            camera.wait_until(lambda: camera.menu_is_open()
                              and camera.focalized_ui_menu.open(camera.board) == (style == 5)
                              and (style == 5 or camera.focalized_ui_menu.closed(camera.board))
                              and (style != 5 or (host_word(camera, 'presented') != presented
                                                  and _settled(camera))),
                              'MENU STYLE ' + LABELS[style] + ' in the open menu',
                              seconds=15, track_frames=False)
        except Exception:
            guide.report['choose_state'] = {name: camera.word(name) for name in (
                'x70_menu_style_selected', 'Focalized_sessionPhase', 'session_error')}
            guide.report['choose_native_menu'] = camera.menu()
            raise
        with guide.step('Choose ' + LABELS[style] + ' in MENU STYLE: the open menu switches'):
            assert_owner(camera, style)
            # The handover finished inside its limits (STOCK once timed out, -215).
            assert not _focal_failed(camera), camera.word('session_error')
            assert camera.menu()['cursor'] == row + 1, (row, camera.menu())
        camera.press('up', navigation=True)
    camera.return_to_shooting()
    saved(camera, 5)


@needs(ITEM, 'STOCK')
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@walkthrough('Choosing FUJIMOD after a FocalUI failure opens the FUJIMOD menu', role='test')
def fujimod_after_failure(camera, guide):
    """A close that timed out (-215 on the X-E2S) left stock's menu at MENU STYLE with
    the failure latched, and choosing FUJIMOD there then did nothing until REC. The choice asks
    for the FUJIMOD menu as MENU does, so it retries."""
    from emulator.testbed.guest_calls import guest_call
    _stock_saved(camera)
    camera.open_menu_item(ITEM)
    guest_call(camera.board, camera.symbols['FM_FocalHost_fail'], 0xffffff29)  # CLOSE_TIMEOUT, -215
    assert _focal_failed(camera)
    select_value(camera, choices(camera).index(5))
    presented = host_word(camera, 'presented')
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: camera.menu_is_open() and camera.focalized_ui_menu.open(camera.board)
                      and host_word(camera, 'presented') != presented and _settled(camera),
                      'the FUJIMOD menu after the failure', seconds=15, track_frames=False)
    with guide.step('Choose FUJIMOD after a failure: the FUJIMOD menu opens'):
        assert camera.word('x70_menu_style_selected') == 5
        assert_owner(camera, 5)
        assert not _focal_failed(camera)
    camera.return_to_shooting()


def _wait_in_place(camera, guide, style, presented):
    try:
        camera.wait_until(lambda: camera.menu_is_open()
                          and camera.focalized_ui_menu.open(camera.board) == (style == 5)
                          and (style == 5 or camera.focalized_ui_menu.closed(camera.board))
                          and (style != 5 or (host_word(camera, 'presented') != presented
                                              and _settled(camera))),
                          'MENU STYLE ' + LABELS[style] + ' in the open menu',
                          seconds=15, track_frames=False)
    except Exception:
        guide.report['choose_state'] = {name: camera.word(name) for name in (
            'x70_menu_style_selected', 'Focalized_sessionPhase', 'session_error')}
        guide.report['choose_native_menu'] = camera.menu()
        raise


@needs(ITEM, 'STOCK')
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@walkthrough('A MENU STYLE choice switches a menu opened in either style at once', role='test')
def choose_in_place_both_directions(camera, guide):
    """The X-E2S owner's camera starts at STOCK: MENU opens stock's menu, and FUJIMOD chosen
    there must show the FUJIMOD menu without leaving it; the FUJIMOD menu opened from REC must
    give way to stock's at a STOCK choice. Q opened next shows the chosen style."""
    _stock_saved(camera)
    for start, style in ((0, 5), (5, 0)):
        camera.press('menu', navigation=True, capture=False)
        camera.wait_until(lambda: camera.menu_is_open()
                          and camera.focalized_ui_menu.open(camera.board) == (start == 5),
                          'MENU opens ' + LABELS[start], seconds=15, track_frames=False)
        with guide.step('MENU opens ' + LABELS[start]):
            assert_owner(camera, start)
        presented = host_word(camera, 'presented')
        choose(camera, guide, style, illustrate=False)
        _wait_in_place(camera, guide, style, presented)
        with guide.step('Choose ' + LABELS[style] + ': the open menu switches'):
            assert camera.word('x70_menu_style_selected') == style
            assert_owner(camera, style)
            assert not _focal_failed(camera), camera.word('session_error')
        camera.return_to_shooting()
        camera.press('q', navigation=True, capture=False)
        camera.wait_until(lambda: camera.focalized_ui_menu.native_q(camera.board) == (style == 5),
                          'Q in ' + LABELS[style], seconds=15, track_frames=False)
        with guide.step('Q opens in ' + LABELS[style]):
            assert camera.focalized_ui_menu.native_q(camera.board) == (style == 5)
            assert camera.focalized_ui_display.owns_display(camera.board) == (style == 5)
        camera.return_to_shooting()


CLOSE_TIMEOUT = 0xffffff29  # FOCALIZED_SESSION_ERROR_CLOSE_TIMEOUT, -215
CLOSED, OPEN, CLOSING = 0, 2, 5


def _phase_is(camera, *phases):
    return camera.word('Focalized_sessionPhase') in phases


def _back_to_live_view(camera, guide, what):
    """BACK closes the FUJIMOD menu, without running into its limit."""
    from .fast_presses import _tap
    # The contact alone: a close that hangs also keeps stock from reading the key.
    with guide.action(capture=False), camera._input():
        camera.input_index = _tap(camera, camera._key_control('back'))
        camera.wait_until(lambda: not _phase_is(camera, OPEN), f'the close after {what} to begin',
                          seconds=3, track_frames=False)
    camera.wait_until(lambda: _phase_is(camera, CLOSED), f'the menu to close after {what}',
                      seconds=18, track_frames=False)
    with guide.step(f'BACK closes the menu after {what}'):
        assert camera.word('session_error') != CLOSE_TIMEOUT, f'the close after {what} timed out'
        assert not _focal_failed(camera), camera.word('session_error')
        assert _closed_over_live_view(camera)


def _live_choices_close(camera, guide, before=lambda: None):
    """MENU, a live FILM SIMULATION and WHITE BALANCE choice, each closed, and MENU after it."""
    from .hero import _published_snapshot, _wait_focalized_ui_page
    from .live_picker import move_to
    from .submenu_types import FILM_SIMULATION, WHITE_BALANCE, _press_picker_key

    for item, name in ((FILM_SIMULATION, 'FILM SIMULATION'), (WHITE_BALANCE, 'WHITE BALANCE')):
        before()
        camera.open_menu_item(item)
        page = _published_snapshot(camera)
        move_to(camera, (page.popup_focused + 1) % page.popup_count)
        _press_picker_key(camera, 'back', f'the SHOOTING menu after {name}',
                          lambda page: not page.popup_open)
        _back_to_live_view(camera, guide, name)
        camera.press('menu', navigation=True, capture=False)
        _wait_focalized_ui_page(camera, 'the FUJIMOD menu', lambda page: page.depth == 1)
        _back_to_live_view(camera, guide, 'MENU')


@needs(ITEM, 'STOCK')
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@walkthrough('The menu closes after a live choice once FUJIMOD replaced STOCK', role='test')
def closes_after_restyle(camera, guide):
    """Choosing FUJIMOD in stock's SET-UP leaves stock's closed cursor there. A live choice then
    had stock draw SET-UP over the shooting display, and each close of Focal's menu ran to its
    limit (-215)."""
    _stock_saved(camera)
    presented = host_word(camera, 'presented')
    choose(camera, guide, 5, illustrate=False)
    _wait_in_place(camera, guide, 5, presented)
    camera.return_to_shooting()
    _live_choices_close(camera, guide)


@needs_linked('Focalized_directLiveApply')
@walkthrough("The menu closes wherever stock's closed cursor stands", role='test')
def closes_with_a_left_over_cursor(camera, guide):
    """The same closes with the cursor written into stock's closed menu, for the bodies whose
    menu style offers no STOCK and for the shooting root (where interval START puts it)."""
    cursor = camera.catalog.cursor_address(camera.symbols)
    active = cursor + camera.inventory.menu['cursor_active']
    stock = camera.catalog.stock_symbols()
    if 5 in choices(camera) and len(choices(camera)) > 1:
        choose(camera, guide, 5, illustrate=False)
    camera.return_to_shooting()
    for root in ('ui_setup_menu_node', 'ui_shooting_menu_node'):
        def leave_cursor():
            camera.return_to_shooting()
            assert not camera.word(active)
            camera.board.write_memory(cursor, stock[root].to_bytes(4, 'little'), 0)
        _live_choices_close(camera, guide, leave_cursor)
        leave_cursor()
        camera.press('q', navigation=True, capture=False)
        camera.wait_until(lambda: _phase_is(camera, OPEN), 'Q', seconds=15, track_frames=False)
        _back_to_live_view(camera, guide, 'Q')


def _stock_shows_setup(camera):
    """Stock draws SET-UP with no menu open, as a live change after SET-UP made it do."""
    from emulator.testbed.guest_calls import guest_call
    from .shooting_menu import stock_setting_ids
    stock = camera.catalog.stock_symbols()
    cursor = camera.catalog.cursor_address(camera.symbols)
    setting = stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_FACEDETECT']
    value = guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)
    camera.board.write_memory(cursor, stock['ui_setup_menu_node'].to_bytes(4, 'little'), 0)
    guest_call(camera.board, stock['ui_request_execution_1e_with_value'], setting, value, 0xf000)
    assert guest_call(camera.board, stock['ui_record_avout_dispatch_candidate'])


@needs_linked('Focalized_directLiveApply')
@walkthrough('MENU pressed while the menu closes opens it again', role='test')
def menu_while_closing(camera, guide):
    """A close usually ends within a millisecond. Here stock has SET-UP on screen, so the close
    waits until a half press takes stock back to its shooting display. MENU is pressed in between."""
    from .fast_presses import _stage, _tap, _wait_ms

    if 5 in choices(camera) and len(choices(camera)) > 1:
        choose(camera, guide, 5, illustrate=False)
    camera.return_to_shooting()
    back, menu = camera._key_control('back'), camera._key_control('menu')
    contact = camera.board.native.contact_input
    for held in (False, True):
        camera.press('menu', navigation=True, capture=False)
        camera.wait_until(lambda: _phase_is(camera, OPEN), 'the menu', seconds=15, track_frames=False)
        _wait_ms(camera, 1000)
        _stock_shows_setup(camera)
        _wait_ms(camera, 500)
        with guide.action(capture=False), camera._input():
            _tap(camera, back)
            _wait_ms(camera, 300)
            assert _phase_is(camera, CLOSING), camera.word('Focalized_sessionPhase')
            camera.input_index = _tap(camera, menu)
            if held:
                contact(menu, None, False)
            _wait_ms(camera, 300)
            assert _phase_is(camera, CLOSING), 'stock took the MENU pressed during the close'
            _tap(camera, 'shutter_button', stage=_stage(camera, 'half_press'), ms=300)
            if held:
                _wait_ms(camera, 500)
                contact(menu, None, True)
        camera.wait_until(lambda: _phase_is(camera, OPEN), 'the menu MENU asked for', seconds=5,
                          track_frames=False)
        _wait_ms(camera, 1000)
        with guide.step('The menu opens after the close' + (', once MENU is released' if held else '')):
            assert _phase_is(camera, OPEN) and camera.focalized_ui_menu.open(camera.board)
            assert not _focal_failed(camera), camera.word('session_error')
        _back_to_live_view(camera, guide, 'the second MENU')


@needs_linked('Focalized_directIntervalStart')
@walkthrough('Interval START keeps the shooting display wherever stock\'s closed cursor stands', role='test')
def interval_start_with_a_left_over_cursor(camera, guide):
    """The interval settings pages do not matter here: this is what START does when they end."""
    from emulator.testbed.guest_calls import guest_call
    from .fast_presses import _wait_ms

    if 5 in choices(camera) and len(choices(camera)) > 1:
        choose(camera, guide, 5, illustrate=False)
    camera.return_to_shooting()
    root = camera.catalog.stock_symbols()['ui_setup_menu_node']
    camera.board.write_memory(camera.catalog.cursor_address(camera.symbols), root.to_bytes(4, 'little'), 0)
    assert guest_call(camera.board, camera.symbols['Focalized_directIntervalStart']) == 1  # FOCALIZED_DIRECT_DONE
    _wait_ms(camera, 1000)
    with guide.step('The shooting display stays after START'):
        assert camera.shooting_display(), camera.render_probe()
