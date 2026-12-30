"""The delete/Fn8 button keeps its assigned function.

A FujiMod action keeps its press, hold and release, and no report is taken.
A stock role runs on the release of a tap or of a hold short of the
shortcut deadline."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_built
from .report import (FUNCTION_SETTING, HOLD_SECONDS, edge, fn_row, focal_open, focal_picker, hold_for,
                     lists_in_order, requested, shortcut_name, shortcut_of, stock_table, wait)


def _snap(camera, offset):
    return camera.word(camera.symbols['snap_log'] + offset)


def assign_fn8(camera, guide, action, title):
    fn8 = fn_row(camera)
    with guide.step(t'Choose {FUNCTION_SETTING.path()}'):
        camera.select_menu_item(FUNCTION_SETTING)
    camera.open_menu_item(FUNCTION_SETTING)
    with guide.step(t'Choose {fn8.path(relative_to=FUNCTION_SETTING)}'):
        camera.select_menu_item(fn8)
    camera.open_menu_item(fn8)
    key = camera.assignment_key(action)
    rows = camera.menu()['raw_items']
    with guide.step(f'Choose {title}'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == key, len(rows))
    camera.press('menu')
    camera.return_to_shooting()


# The action is SNAP FOCUS's hold, which a body's selection can leave out.
@needs_built('snap-focus')
@walkthrough('Keep a FujiMod action held on the delete button')
def bound_button(camera, guide):
    camera.set_focus_mode('mf')
    assign_fn8(camera, guide, 'snap_focus', 'SNAP FOCUS')
    serial = camera.word('report_serial')
    holds = _snap(camera, 0x0c)
    with guide.step(f'Hold the {shortcut_name(camera)} for instant AF'):
        with guide.action():
            edge(camera, shortcut_of(camera), True)
            # The binding's own 400 ms hold, then well past the shortcut deadline.
            wait(camera, lambda: _snap(camera, 0x0c) == holds + 1, 3, 'Snap Focus hold on the Fn button')
            hold_for(camera, HOLD_SECONDS + .5)
            assert not requested(camera)
            edge(camera, shortcut_of(camera), False)
        assert _snap(camera, 0x0c) == holds + 1
        assert camera.word('report_serial') == serial and camera.word('report_visible') == 0


# A stock role on the Fn button: IMAGE QUALITY opens its picker on the button's release.
QUALITY_ROLE = ref(menu=0x2b, key=0x0b)


def assign_stock_fn8(camera, guide):
    fn8 = fn_row(camera)
    with guide.step(t'Choose {FUNCTION_SETTING.path()}'):
        camera.select_menu_item(FUNCTION_SETTING)
    camera.open_menu_item(FUNCTION_SETTING)
    with guide.step(t'Choose {fn8.path(relative_to=FUNCTION_SETTING)}'):
        camera.select_menu_item(fn8)
    camera.open_menu_item(fn8)
    role = ref(menu=QUALITY_ROLE.menu, key=QUALITY_ROLE.key, via=fn8)
    with guide.step(t'Choose {role}'):
        camera.select_menu_item(role)
    camera.press('menu')
    camera.return_to_shooting()


def fn_ready(camera):
    # Stock ui_operation_kind_is_eligible (0x1042640) rejects Fn while
    # timer 53 owns the transient shooting display.
    wait(camera, lambda: not camera.word(camera.symbols['frame_policy'] + 0xc5bc + 53*4), 5,
         'stock Fn display timer gate')


def cursor_active(camera):
    return bool(camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']))


def current_quality(camera):
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.target import stock_setting_ids
    setting = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_QUALITY']
    return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)


def picker_shown(camera, before, picker, quality):
    """The IMAGE QUALITY picker: FocalUI's, on the current `quality`,
    where it owns the menus, else stock's, with rows and an active cursor.

    The menu pointer keeps its last value after a picker closes, so the first
    opening is a change from the earlier pointer and later ones return to it."""
    focal = focal_picker(camera)
    if focal is not None:
        keys = list(focal.option_keys[:focal.options_listed])
        return (focal.picker_current == quality
                and lists_in_order(keys, stock_table(camera, 'UI_SETP_QUALITY')))
    if focal_open(camera):
        return False
    menu = camera.menu()
    pointer = menu['pointer']
    if picker is not None:
        target = pointer == picker
    else:
        target = pointer not in (before, camera.address('shooting'))
    return (target and cursor_active(camera)
            and menu['selected_item'] is not None and bool(menu['raw_items']))


@walkthrough('Tap or briefly hold the delete button for its assigned function')
def stock_role(camera, guide):
    camera.set_focus_mode('mf')
    assign_stock_fn8(camera, guide)
    serial = camera.word('report_serial')
    quality = current_quality(camera)
    picker = None
    for seconds in (.3, HOLD_SECONDS - .1):
        fn_ready(camera)
        with guide.step(f'Hold the delete button for {seconds:g} seconds'):
            with guide.action():
                before = camera.menu()['pointer']
                assert not cursor_active(camera)
                edge(camera, shortcut_of(camera), True)
                hold_for(camera, seconds)
                # The timed press stays private until release.
                assert not cursor_active(camera) and not focal_open(camera) and not requested(camera)
                edge(camera, shortcut_of(camera), False)
                wait(camera, lambda: picker_shown(camera, before, picker, quality), 3,
                     'IMAGE QUALITY picker after the release')
                if focal_picker(camera) is None:
                    picker = camera.menu()['pointer']
            assert camera.word('report_serial') == serial and not requested(camera)
            assert camera.word('report_visible') == 0
        with guide.step('Press MENU/OK to keep the current IMAGE QUALITY'):
            camera.press('menu')
            camera.return_to_shooting()
