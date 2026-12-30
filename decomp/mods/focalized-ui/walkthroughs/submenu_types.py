"""One walkthrough per kind of stock submenu, through native input, so Focalized UI's
version of each can be compared with stock's.

fn_setting: SET-UP > BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING down to a
button's function list."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.films.catalog import CARD_FILES
from tools.walkthroughs.framing.rows import RATIO_EDITOR, ratio_page
from tools.walkthroughs.target import stock_setting_ids
from emulator.viewer.probe_table import ProbeTable

BUTTON_DIAL_SETTING = ref(menu='ui_setup_menu_node', key=0x5a)

# These guides choose every compiled film, so the card starts with no film
# hidden; HIDE FILMS otherwise starts MONOCHROME, its filters and SEPIA hidden.
# A build without HIDE FILMS ignores the section.
FILM_FILES = {**CARD_FILES, 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'}


def _menu_changed(camera, before, label):
    after = camera.menu()
    assert (after['pointer'], after['cursor']) != (before['pointer'], before['cursor']), \
        (label, after['pointer'])
    return after


@walkthrough('Assign functions to Fn1 through Fn4')
def fn_setting(camera, guide):
    _fn_assignments(camera, guide, 0, 4, all_functions=False)


@walkthrough('Assign functions to the remaining Fn buttons')
def fn_setting_remaining(camera, guide):
    _fn_assignments(camera, guide, 4, None, all_functions=False)


@walkthrough('Assign the first half of Fn functions')
def fn_functions(camera, guide):
    _fn_assignments(camera, guide, 0, 1, all_functions=True, catalog_part=0)


@walkthrough('Assign the remaining Fn functions', start_from=fn_functions)
def fn_functions_remaining(camera, guide):
    _fn_assignments(camera, guide, 0, 1, all_functions=True, catalog_part=1)


def _fn_assignments(camera, guide, first_slot, stop, *, all_functions, catalog_part=0):
    from contextlib import nullcontext
    from .hero import _app_row, _published_snapshot, _wait_focalized_ui_page
    from emulator.testbed.guest_calls import guest_call
    from tools.bringup.reference_inputs import firmware_document

    stock_node = camera.symbols['ui_qfn_fn_assignment_node']
    children = camera.word(stock_node + 0x18)
    stock_choices = []
    for index in range(1000):
        key = camera.word(children + index * 8)
        if key == 0x7ffffffe:
            break
        stock_choices.append(key)
    assert len(stock_choices) == len(camera._menu_references().stock.nodes[stock_node]['rows'])
    facts = firmware_document(camera.inventory.camera_catalog.entry)
    code_count = facts['facts']['menu_symbol_tables']['value']['code'][
        str(camera.word(stock_node + 8))]['count']
    qfn = camera.inventory.qfn
    catalog = None
    visible = None
    selector_setting = None
    function_keys = {}

    def assigned(slot):
        owner = guest_call(camera.board, camera.symbols['x70_qfn_assigned'], slot)
        if owner:
            if owner not in function_keys:
                function_keys[owner] = guest_call(camera.board, camera.symbols['x70_qfn_fn_key'],
                                                  code_count, owner)
            return function_keys[owner]
        value = guest_call(camera.board, camera.symbols['ui_setting_get_current_profile_value_forward'],
                           camera.setting_name('UI_SETP_FUNC_SET') + slot, 0)
        return guest_call(camera.board, camera.symbols['uicom_map_setting_code'],
                          camera.setting_name('UI_SETP_FUNC_SET'), value, 1, 0)

    def wait_for_popup(opened, description):
        def shown():
            popup = camera.focalized_ui_menu.popup_open(camera.board)
            return popup is not None and popup == opened

        camera.wait_until(shown, description, seconds=15, track_frames=False)

    overview = ref(menu='ui_qfn_fn_buttons_node')
    functions = 'ui_qfn_fn_assignment_node'
    with camera._focalized_ui_navigation(capture=False):
        camera.open_menu_item(overview)
    buttons = len(camera.menu()['raw_items'])
    for slot in range(first_slot, buttons if stop is None else stop):
        button = ref(menu='ui_qfn_fn_buttons_node', key=slot)
        with camera._focalized_ui_navigation(capture=False):
            camera.select_menu_item(button)
        description = camera.focalized_ui_menu.describe(camera.board)
        assert description is not None and not description.popup and description.cursor == slot, (
            slot, description)
        with guide.step(f'View Fn{slot + 1} on the camera diagram') \
                if slot == first_slot else nullcontext():
            assert camera.focalized_ui_menu.open(camera.board)
            page = _published_snapshot(camera)
            assert page.focused == slot and page.item_count == buttons and not page.popup_open
        original = assigned(slot)
        with camera._focalized_ui_navigation(capture=False):
            camera.press('ok', navigation=True, capture=False)
        wait_for_popup(True, f'Fn{slot + 1} BUTTON SETTING opens')
        if catalog is None:
            # Late initialization can register functions while the camera is
            # opening the menu. Read the registry after the list is published.
            catalog = set(stock_choices)
            function_keys.clear()
            for index in range(camera.word(qfn['used'])):
                binding = camera.word(qfn['bindings'] + index * 4)
                if camera.word(binding + qfn['assignments']) & 2:
                    owner = camera.word(binding + qfn['owner'])
                    # The registry appends Fn bindings in registration order;
                    # their keys are the stock code count plus that index.
                    function_keys[owner] = code_count + len(function_keys)
                    catalog.add(function_keys[owner])
        with guide.step(f'Open Fn{slot + 1} BUTTON SETTING') \
                if slot == first_slot else nullcontext():
            page = _published_snapshot(camera)
            assert camera.focalized_ui_menu.open(camera.board) and page.popup_open
            menu = camera.menu()
            rows = menu['raw_items']
            keys = [row['value'] for row in rows]
            live_setting = camera.word(menu['pointer'] + 8)
            if visible is None:
                # All Fn buttons use the same assignment selector. Query its
                # availability once and compare every button's list to it.
                selector_setting = live_setting
                visible = {key for key in catalog if guest_call(
                    camera.board, camera.symbols['ui_setting_availability'], live_setting, key) != 3}
            assert live_setting == selector_setting, (hex(live_setting), hex(selector_setting))
            assert page.popup_count == len(keys) == len(visible), (
                page.popup_count, len(keys), len(visible), hex(live_setting),
                sorted(set(keys) - visible), sorted(visible - set(keys)))
            assert len(keys) == len(set(keys)) and set(keys) == visible, (
                sorted(set(keys) - visible), sorted(visible - set(keys)))
            assert page.popup_focused == page.popup_current
            choices = [row['value'] for row, status in zip(rows, menu['item_statuses'])
                       if status < 2]
        with camera._focalized_ui_navigation(capture=False):
            camera.press('down', navigation=True, capture=False)
            camera.press('back', navigation=True, capture=False)
        description = camera.focalized_ui_menu.describe(camera.board)
        assert description is not None and not description.popup \
            and description.cursor == slot, (slot, description)
        assert assigned(slot) == original
        with guide.step('Cancel without changing the assignment') \
                if slot == first_slot else nullcontext():
            page = _published_snapshot(camera)
            assert not page.popup_open and page.focused == slot

        # The catalog guide covers every function; the button guide covers every slot.
        if all_functions:
            # Reopening the list focuses the last assignment. Walk from that
            # position so each successive choice is adjacent, including wrap.
            start = choices.index(original) if original in choices else 0
            ordered = choices[start:] + choices[:start]
            midpoint = (len(ordered) + 1) // 2
            targets = ordered[:midpoint] if catalog_part == 0 else ordered[midpoint:]
        else:
            # Exercise a neighboring assignment on every button. The catalog
            # guide selects the complete list, so this walkthrough need not
            # navigate across the list to find distinct sample values.
            if original in choices:
                current = choices.index(original)
                target = choices[current + 1] if current + 1 < len(choices) else choices[current - 1]
            else:
                target = choices[(slot + 1) % len(choices)]
            targets = [target]
        for index, key in enumerate(targets + [original]):
            with camera._focalized_ui_navigation(capture=False):
                camera.press('ok', navigation=True, capture=False)
            wait_for_popup(True, 'the Fn function list')
            # Every Fn button opens the same stock function list.
            with camera._focalized_ui_navigation(capture=False):
                camera.select_menu_item(ref(menu=functions, key=key, via=button))
            selected = camera.menu()['selected_item']
            assert selected is not None and selected['value'] == key, (slot, key, selected)

            def committed():
                return camera.focalized_ui_menu.popup_open(camera.board) is False

            camera.press('ok', navigation=True, capture=False)
            camera.wait_until(committed, 'the committed Fn function', seconds=15,
                              track_frames=False)
            assert assigned(slot) == key
            # Illustrate the first assignment once; every remaining function
            # is still selected, committed and checked.
            with guide.step(f'Set Fn{slot + 1} function', hold=.25) \
                    if slot == first_slot and index == 0 \
                    else nullcontext():
                assert camera.focalized_ui_menu.open(camera.board)
                page = _published_snapshot(camera)
                assert not page.popup_open and page.focused == slot
                assert _app_row(camera, slot).value.utf8, (slot, key)
    with camera._focalized_ui_navigation(capture=False):
        camera.press('back', navigation=True, capture=False)
    with guide.step('Return to BUTTON/DIAL SETTING'):
        assert camera.focalized_ui_menu.open(camera.board)
        assert not _published_snapshot(camera).popup_open


@walkthrough('Toggle the DISP. CUSTOM SETTING checklist')
def disp_custom(camera, guide):
    from .hero import _app_row, _published_snapshot, _setting_value
    from tools.focalized_ui.model import ROW_KIND_CHECKBOX_ON, ROW_KIND_CHECKBOX_OFF

    # The DISPITEM scene uses menu node 0x15 (UI_SETP_LCD_CUSTOM).
    camera.open_menu_item(ref(menu=0x15))
    with guide.step('View DISP. CUSTOM SETTING'):
        menu = camera.menu()
        count = len(menu['raw_items'])
        assert menu['menu_id'] == 0x15
        assert menu['setting_id'] == camera.setting_name('UI_SETP_LCD_CUSTOM')
        page = _published_snapshot(camera)
        assert page.popup_open and page.popup_count == count
        opening_row = page.focused

    # Exercise both ON and OFF for every exposed setting through MENU/OK.
    stock = camera._menu_references().stock.nodes
    settings = [stock[row['child_pointer']]['setting'] for row in menu['raw_items']]
    names = {setting: name for name, setting in camera.setting_names().items()}
    assert len(set(settings)) == count
    assert all(names[setting].startswith('UI_SETP_LCD_CUSTOM_') for setting in settings), settings
    for index, setting in enumerate(settings):
        page = _published_snapshot(camera)
        assert page.popup_focused == index
        before = _setting_value(camera, setting)
        assert before in (0, 1)
        for expected in (1 - before, before):
            # Stock stores 0 for a shown item and draws its box checked.
            shown = expected == 0
            def toggled():
                description = camera.focalized_ui_menu.describe(camera.board)
                return (description is not None and description.popup
                        and description.cursor == index and index < description.count
                        and description.rows[index].checked == shown)

            # The illustrated step captures the settled result after the
            # native input and its assertions; do not capture it twice.
            camera.press_and_wait('ok', toggled, 'the toggled display item')
            with guide.step('Toggle the focused display item', hold=.25):
                assert _setting_value(camera, setting) == expected
                assert camera.menu()['selected_item']['checked'] == shown
                page = _published_snapshot(camera)
                assert page.popup_open and page.popup_focused == index
                assert _app_row(camera, index, option=True).kind == (
                    ROW_KIND_CHECKBOX_ON if shown else ROW_KIND_CHECKBOX_OFF)
        if index < count - 1:
            camera.press('down', navigation=True)

    camera.press('up', navigation=True)
    assert _published_snapshot(camera).popup_focused == count - 2
    camera.press('back', navigation=True)
    with guide.step('Return to SCREEN SET-UP'):
        page = _published_snapshot(camera)
        assert not page.popup_open and page.focused == opening_row
    camera.press('ok', navigation=True)
    assert _published_snapshot(camera).popup_open


@card_files({'FUJIMOD/SETTINGS.JSN':
             b'{"screen":{"custom_aspect_ratios":[{"width":2,"height":1}]}}'})
@walkthrough('Toggle enabled aspect ratios in EDIT ASPECT RATIOS')
def edit_aspects(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.text_entry import keyboard

    def call(name, *arguments):
        return guest_call(camera.board, camera.symbols[name], *arguments)

    def enabled_ratios():
        return {call('shape_aspect_ratio_at', index, 1)
                for index in range(call('shape_aspect_ratio_count', 1))}

    editor = ref(menu=RATIO_EDITOR)
    camera.select_menu_item(editor)
    opening = camera.menu()
    camera.open_menu_item(editor)
    editor_node = camera.menu()['pointer']

    def rows():
        menu = camera.menu()
        assert menu['pointer'] == editor_node
        return [row for row, status in zip(menu['raw_items'], menu['item_statuses']) if status != 3]

    def selected(key):
        return camera.menu()['pointer'] == editor_node and camera.menu()['selected_item']['value'] == key

    with guide.step('View EDIT ASPECT RATIOS'):
        count = call('shape_aspect_ratio_count', 0)
        assert len(rows()) == count + 1 and selected(0)
        catalog = [call('shape_aspect_ratio_at', index, 0) for index in range(count)]
        assert {3 | 2 << 16, 4 | 3 << 16, 1 | 1 << 16} <= set(catalog)
        first = catalog[0]
        assert camera.menu_row(rows()[0]['index'])['label'].startswith(
            f'{first & 0xffff}:{first >> 16}')

    custom_index = None
    for index in range(count):
        ratio = call('shape_aspect_ratio_at', index, 0)
        assert selected(index)
        if call('shape_aspect_ratio_custom', ratio):
            custom_index = index
        else:
            before = enabled_ratios()
            for expected in (before ^ {ratio}, before):
                camera.press('ok')
                with guide.step('Toggle the focused aspect ratio', hold=.25):
                    assert enabled_ratios() == expected
                    assert selected(index)
                    assert camera.menu_row(rows()[index]['index'])['checked'] == (ratio in expected)
        camera.press('down', navigation=True)

    with guide.step('Open ADD RATIO'):
        assert camera.menu_row(rows()[-1]['index'])['label'] == 'ADD RATIO'
    camera.press('ok')
    with guide.step('View the native ratio text editor'):
        assert keyboard(camera)['text'] == ''
    camera.press('back', navigation=True)
    camera.wait_until(lambda: camera.menu()['pointer'] == editor_node,
                      'aspect ratio editor after canceling ADD RATIO')
    with guide.step('Return to the aspect ratio window'):
        assert camera.menu()['pointer'] == editor_node

    assert custom_index is not None
    camera.select_menu_item(ref(menu=ratio_page(custom_index)))
    camera.press('ok')
    with guide.step('View the custom ratio actions'):
        # The page is computed: its rows are the mod's handles, but what it
        # lists is the three actions the record's page lists.
        page = camera.menu()
        assert [camera.menu_row(row['index'])['label'] for row, status in
                zip(page['raw_items'], page['item_statuses']) if status != 3] == [
                    'ENABLED', 'EDIT RATIO', 'DELETE'], page['raw_items']
    camera.press('back', navigation=True)
    camera.wait_until(lambda: camera.menu()['pointer'] == editor_node,
                      'aspect ratio editor after custom ratio actions')
    with guide.step('Return to the aspect ratio window'):
        assert selected(custom_index)
    camera.press('back', navigation=True)
    with guide.step('Return to SHAPE & ASPECT'):
        assert camera.menu()['pointer'] == opening['pointer']
        assert camera.menu()['selected_item']['value'] == opening['selected_item']['value']


def _quick_edit(camera, guide, catalog_part):
    from contextlib import nullcontext
    from .hero import _app_row, _published_snapshot, _wait_focalized_ui_page

    def popup():
        return _wait_focalized_ui_page(camera, 'the Quick Menu assignment list',
            lambda page: bool(page.popup_open))

    def assignment():
        # The slot's list is open: the option its action holds. A tile draws
        # its function without reading the action, so a closed slot has no
        # value to read.
        value = camera.menu()['selected_item']['current_value']
        assert value is not None
        return value

    def applies():
        seen = camera.focalized_ui_menu.observed(camera.board)
        return None if seen is None else int(seen.applied_count)

    with camera._focalized_ui_navigation():
        camera.select_menu_item(ref(menu=0x69))
        opening = camera.menu()
        camera.open_menu_item(ref(menu=0x69))
    with guide.step('View EDIT/SAVE QUICK MENU'):
        page = _published_snapshot(camera)
        assert not page.popup_open and page.item_count == 16 and page.focused == 0
        assert camera.menu()['menu_id'] == 0x69
        assert camera.focalized_ui_menu.open(camera.board) and page.title.utf8
        assert all(_app_row(camera, slot).label.utf8 for slot in range(16))
        if catalog_part == 'slots' and 'recipes_qfn_status' in getattr(camera, 'symbols', {}):
            assert page.focused_label.utf8 == b'CUSTOM SETTINGS', page.focused_label.utf8

    # The slot tour saves each position; the catalog segments commit every
    # function, including stock choices and enrolled mods.
    # Right traverses all tiles; down moves one whole row.
    catalog = None
    labels = set()
    slots = 16 if catalog_part == 'slots' else 1
    for slot in range(slots):
        page = _published_snapshot(camera)
        assert not page.popup_open and page.focused == slot
        assert page.title.utf8 == page.focused_label.utf8
        if slot == 0:
            with guide.step('Choose the Quick Menu slot', hold=.25):
                assert page.focused == slot
        # The same catalog is illustrated once; each remaining slot still
        # checks the complete list and saves a function through native input.
        with guide.step('View the slot function list') if slot == 0 else nullcontext():
            camera.press('ok', navigation=True, capture=False)
            page = popup()
            menu = camera.menu()
            before = assignment()
            assert camera.focalized_ui_menu.open(camera.board) and page.popup_open
            keys = [row['value'] for row in menu['raw_items']]
            assert page.popup_count == len(keys) and len(keys) >= 28
            assert page.popup_current >= 0 and keys[page.popup_current] == before
            if catalog is None:
                catalog = tuple(keys)
            else:
                assert tuple(keys) == catalog
        # A function the body cannot assign now is listed disabled.
        allowed = [key for key, status in zip(keys, menu['item_statuses']) if status < 2]
        current = allowed.index(before) if before in allowed else -1
        choices = [allowed[(current + 1) % len(allowed)]]
        if slot == 0 and catalog_part != 'slots':
            middle = len(allowed) // 2
            choices = allowed[:middle] if catalog_part == 0 else allowed[middle:]
            if before in choices:
                selected = choices.index(before)
                choices = choices[selected + 1:] + choices[:selected + 1]
        for index, key in enumerate(choices):
            with guide.step('Save the Quick Menu assignment', hold=.25):
                # Native selection and acceptance share one destination
                # capture. Each option is still selected, committed and
                # checked; the popup's intermediate scroll need not finish
                # before MENU/OK accepts its highlighted key.
                with camera._focalized_ui_navigation():
                    camera.select_menu_item(ref(menu=0x6a + slot, key=key))
                    page = popup()
                    assert keys[page.popup_focused] == key
                    label = page.popup_focused_label.utf8
                    assert label.decode('utf-8').isprintable(), (key, label)
                    labels.add(label)
                    applied = applies()
                    def saved_tile():
                        # The menu applied the key to the slot's action.
                        menu = camera.menu()
                        seen = camera.focalized_ui_menu.observed(camera.board)
                        return bool(menu['screen_kind'] == 'grid' and menu['cursor'] == slot
                            and seen is not None and seen.applied_count != applied
                            and seen.applied_key == key)
                    camera.press_and_wait('ok', saved_tile, 'the saved Quick Menu tile')
                    page = _published_snapshot(camera)
                    # The tile reads the function its slot now holds.
                    name = _app_row(camera, slot).label.utf8
                    assert name and label.endswith(name), (key, label, name)
                    assert page.focused_label.utf8 == name, (page.focused_label.utf8, name)
                    assert page.title.utf8 == name
                    assert camera.focalized_ui_menu.open(camera.board)
            if index + 1 < len(choices):
                camera.press('ok', navigation=True, capture=False)
                popup()

        # Canceling a different highlighted choice preserves the saved assignment.
        if slot == 0:
            for symbol, expected in (
                ('shape_qfn_status', b'ASPECT RATIO'),
                ('shape_surround_qfn_status', b'SURROUND VIEW'),
                ('recipes_qfn_status', b'CUSTOM SETTINGS'),
            ):
                if catalog_part == 1 and symbol in getattr(camera, 'symbols', {}):
                    assert expected in labels, (symbol, labels)
            with guide.step('Cancel a different function'):
                with camera._focalized_ui_navigation():
                    name = _app_row(camera, slot).label.utf8
                    camera.press('ok', navigation=True, capture=False)
                    popup()
                    saved = assignment()
                    applied = applies()
                    camera.press('down', navigation=True, capture=False)
                    page = popup()
                    assert keys[page.popup_focused] != saved
                    camera.press('back', navigation=True, capture=False)
                    _wait_focalized_ui_page(camera, 'the Quick Menu tile after canceling',
                        lambda page: not page.popup_open)
                    assert applies() == applied
                    assert _app_row(camera, slot).label.utf8 == name
        if slot + 1 < slots:
            camera.press('right', navigation=True)

    # Check the second axis and return to the menu with BACK END.
    if slots == 16:
        camera.press('up', navigation=True)
        assert _published_snapshot(camera).focused == 11
        camera.press('down', navigation=True)
        assert _published_snapshot(camera).focused == 15
    # BACK slides the grid away before publishing its parent menu.
    camera.press_and_wait('back', lambda: camera.menu()['pointer'] == opening['pointer'],
                          'BUTTON/DIAL SETTING after closing the Quick Menu editor')
    with guide.step('Return to BUTTON/DIAL SETTING'):
        assert camera.menu()['pointer'] == opening['pointer']
        assert camera.menu()['selected_item']['value'] == opening['selected_item']['value']


@walkthrough('Reassign every Quick Menu slot in EDIT/SAVE QUICK MENU')
def quick_edit(camera, guide):
    _quick_edit(camera, guide, 'slots')


@walkthrough('Assign the first half of Quick Menu functions', start_from=quick_edit)
def quick_edit_functions(camera, guide):
    _quick_edit(camera, guide, 0)


@walkthrough('Assign the remaining Quick Menu functions', start_from=quick_edit_functions)
def quick_edit_remaining(camera, guide):
    _quick_edit(camera, guide, 1)

@walkthrough('Set INTERVAL TIMER SHOOTING and cancel START WAITING TIME')
def interval(camera, guide):
    from .hero import _published_snapshot, _setting_value

    def settings():
        return [_setting_value(camera, setting) for setting in range(camera.setting_name('UI_SETP_INTERVAL_HOUR'), camera.setting_name('UI_SETP_INTERVAL_START_MINUTE') + 1)]

    def press(key):
        camera.press(key, navigation=True)

    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8e))
    camera.press('right', navigation=True)
    with guide.step('View INTERVAL/NUMBER OF TIMES'):
        assert _published_snapshot(camera).editor_open
        original = settings()

    # Every field is changed by native input. Cancel must leave all stock
    # settings unchanged; END accepts the first four before opening page two.
    for field in range(4):
        press('up')
        if field != 3:
            press('right')
    press('back')
    with guide.step('Cancel the interval changes'):
        assert not _published_snapshot(camera).editor_open
        assert settings() == original

    press('ok')
    expected = original[:4]
    expected[0] = (expected[0] + 1) % 25
    if expected[0] == 24:
        expected[1:3] = [0, 0]
    for field in range(4):
        press('up')
        if field in (1, 2):
            expected[field] = 0 if expected[0] == 24 else (expected[field] + 1) % 60
        elif field == 3:
            expected[field] = expected[field] % 999 + 1
        with guide.step('Edit ' + ('interval hours', 'interval minutes',
                                  'interval seconds', 'number of times')[field], hold=.25):
            assert _published_snapshot(camera).editor_open
            assert settings() == original
        if field != 3:
            press('right')
    press('ok')
    with guide.step('END opens START WAITING TIME'):
        assert _published_snapshot(camera).editor_open
        assert settings() == expected + original[4:]
    press('up')
    press('right')
    press('up')
    with guide.step('Edit the start waiting time'):
        assert _published_snapshot(camera).editor_open
        assert settings() == expected + original[4:]
    press('back')
    with guide.step('BACK returns to INTERVAL/NUMBER OF TIMES'):
        assert _published_snapshot(camera).editor_open
        assert settings() == expected + original[4:]
    press('back')
    with guide.step('Cancel the interval editor'):
        assert not _published_snapshot(camera).editor_open
        assert settings() == expected + original[4:]
    press('ok')
    with guide.step('Reopen the saved interval and count'):
        assert _published_snapshot(camera).editor_open
        assert settings() == expected + original[4:]
    press('back')


def _observe_interval_start(camera):
    """Each entry to stock's START handler with its return address, and every
    stock handoff. GL's START is its direct call; stock's own OK enters the
    handler from machine 71's dispatcher."""
    from fujimod.emulator import registers
    from .confirmations import _observe
    entries = []
    address = camera.symbols['ui_record_request_2_1f_00fdfc30']
    def observe(cpu):
        entries.append(cpu.reg_read(registers.LR) & ~1)
    for alias in (0, 0x40000000):
        camera._probes.setdefault(address + alias, [])
        camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(address + alias, []).append(observe)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    camera.guide.report['interval_cursor_requests'] = _observe(camera, 'menu_cursor_dispatch_and_refresh')
    return entries, _observe(camera, 'Focalized_sessionStockBeginHandoff')


def _interval_value(camera, setting):
    if camera.catalog.entry['id'] == 'x70-110':
        from .hero import _setting_value

        return _setting_value(camera, setting)
    from emulator.testbed.guest_calls import guest_call

    getter = camera.symbols['ui_setting_get_current_profile_value_forward']
    return guest_call(camera.board, getter, setting, 0)


def _assert_direct_start(camera, entries, handoffs):
    direct = camera.symbols['Focalized_directIntervalStart'] & ~0x40000000
    assert len(entries) == 1, [hex(entry) for entry in entries]
    assert 0 < (entries[0] & ~0x40000000) - direct < 0x100, (hex(entries[0]), hex(direct))
    assert not handoffs, handoffs


def _open_start_waiting_time(camera, guide):
    from .hero import _published_snapshot
    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8e))
    camera.press('right', navigation=True)
    with guide.step('View the interval before starting'):
        assert _published_snapshot(camera).editor_open
    camera.press('ok', navigation=True)
    with guide.step('View START WAITING TIME'):
        assert _published_snapshot(camera).editor_open


@walkthrough('Start interval shooting with a waiting time')
def interval_start(camera, guide):
    from contextlib import nullcontext

    from emulator.viewer.x70_110.power import expect_interval_standby
    from .hero import _published_snapshot
    from .menu_walk import _require_stock_cursor_inactive

    _open_start_waiting_time(camera, guide)
    settings = stock_setting_ids(camera.catalog.entry['id'])
    hours = settings['UI_SETP_INTERVAL_START_HOUR']
    minutes = settings['UI_SETP_INTERVAL_START_MINUTE']
    status = settings['UI_SETP_INTERVAL_STATUS']
    original_hours = _interval_value(camera, hours)
    original_minutes = _interval_value(camera, minutes)
    target_hours = 1 if original_hours != 1 else 2
    for _ in range((target_hours - original_hours) % 25):
        camera.press('up', navigation=True)
    camera.press('right', navigation=True)
    # Crossing 24 hours clamps minutes to zero.
    preceding_minutes = 0 if original_hours > target_hours else original_minutes
    target_minutes = (preceding_minutes + 1) % 60
    camera.press('up', navigation=True)
    with guide.step('Start interval shooting with the selected waiting time'):
        assert _published_snapshot(camera).editor_open
        assert _interval_value(camera, hours) == original_hours
        assert _interval_value(camera, minutes) == original_minutes
    entries, handoffs = _observe_interval_start(camera)
    cursor = camera.word('menu_cursor')
    # The X70's power receipt has body-specific instruction addresses.
    standby = expect_interval_standby(camera) if camera.catalog.entry['id'] == 'x70-110' else nullcontext()
    with standby, _require_stock_cursor_inactive(camera) as cursor_free:
        camera.press('ok', capture=False)
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0,
                          'FocalUI closes after the delayed start', seconds=10, track_frames=False)
        # The shooting layer may keep the display; the menu does not.
        assert not camera.focalized_ui_menu.open(camera.board)
        assert _interval_value(camera, status) == 1
        assert _interval_value(camera, hours) == target_hours
        assert _interval_value(camera, minutes) == target_minutes
        _assert_direct_start(camera, entries, handoffs)
        if cursor_free:
            requests = guide.report['interval_cursor_requests']
            assert [2, 1, 0x1f] in requests, requests
            assert camera.word('menu_cursor') == cursor == 0, requests


@still_capture_inputs
@walkthrough('Start interval shooting now and take its frame')
def interval_start_now(camera, guide):
    from .confirmations import _jpeg_paths, _observe
    from .hero import _wait_focalized_ui_page
    from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
    from .raw_conversion import _prepare_lensless_still_capture

    target = camera.catalog.entry['id']
    if target == 'xe2-411':
        with _require_stock_cursor_inactive(camera):
            _press_camera_contact(camera, 'menu')
            page = _wait_focalized_ui_page(camera, 'Shooting menu', lambda current: current.depth == 1)
            _prepare_lensless_still_capture(camera, page)
            camera.return_to_shooting()
    settings = stock_setting_ids(target)
    names = ('HOUR', 'MINUTE', 'SECOND', 'TIMES', 'START_HOUR', 'START_MINUTE')
    fields = [settings['UI_SETP_INTERVAL_' + name] for name in names]
    status = settings['UI_SETP_INTERVAL_STATUS']
    # Stock's defaults take one frame without any waiting time.
    assert [_interval_value(camera, setting) for setting in fields] == [0, 1, 0, 1, 0, 0]
    _open_start_waiting_time(camera, guide)
    before = _jpeg_paths(camera)
    entries, handoffs = _observe_interval_start(camera)
    cursor = camera.word('menu_cursor')
    settings_written = _observe(camera, 'ui_setting_set_current_profile_value_forward')
    with _require_stock_cursor_inactive(camera) as cursor_free:
        camera.press('ok', capture=False)
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0,
                          'FocalUI closes after the immediate start', seconds=10, track_frames=False)
        with guide.step('FocalUI returns to the shooting display', still=False):
            # The shooting layer may keep the display; the menu does not.
            assert not camera.focalized_ui_menu.open(camera.board)
            assert [_interval_value(camera, setting) for setting in fields[-2:]] == [0, 0]
        camera.wait_until(lambda: (paths := _jpeg_paths(camera)) is not None and len(paths - before) == 1,
                          'the interval frame on the card', seconds=30, track_frames=False)
        with guide.step('The interval frame is on the card'):
            assert len(_jpeg_paths(camera) - before) == 1
            assert [status, 1, 0] in settings_written, settings_written
            assert _interval_value(camera, status) == 0
            _assert_direct_start(camera, entries, handoffs)
            if cursor_free:
                requests = guide.report['interval_cursor_requests']
                assert [2, 1, 0x1f] in requests, requests
                assert camera.word('menu_cursor') == cursor == 0, requests


FILM_SIMULATION = ref(menu='ui_shooting_menu_node', key=0x16)
WHITE_BALANCE = ref(menu='ui_shooting_menu_node', key=0x1f)


def _press_picker_key(camera, key, description, predicate):
    from .hero import (_counter_delta, _session_counter_snapshot, _wait_focalized_ui_page)

    before = _session_counter_snapshot(camera)
    camera.press(key, navigation=True, capture=False)

    def presented(page):
        counters = _session_counter_snapshot(camera)
        # A native editor handoff can reopen GL and reset its flip count.
        # Require the new session's latest model frame, not its retained frame.
        advanced = _counter_delta(before['presented'],
                                  counters['presented'])
        return (0 < advanced < 0x80000000
                and counters['requested'] == counters['laid_out']
                == counters['presented']
                and not camera.word(camera.symbols['FM_FocalHost_animationRunning'])
                and predicate(page))

    return _wait_focalized_ui_page(camera, description, presented, session_before=before)


def _live_picker_options(camera, guide, row, setting, expected_count, *, expected_keys=None,
                         indices=None):
    from .live_picker import choose_every_option

    camera.open_menu_item(row)
    menu = camera.menu()
    assert menu['setting_id'] == setting
    keys = [entry['value'] for entry in menu['raw_items']]
    assert len(keys) == expected_count, keys
    if expected_keys is not None:
        assert keys == list(expected_keys), keys
    choose_every_option(camera, guide, expected_keys=keys,
                        indices=indices(keys) if indices is not None else None)
    return keys


def _film_simulation(camera, guide, cards):
    """Choose the picker's built-in films, or its card films."""
    from .hero import _published_snapshot, _setting_value

    available = {row['name'] for row in camera.inventory.manifest['availability']
                 if row['available']}
    expected = picker = None
    if available & {'film-sims', 'card-films'}:
        from tools.walkthroughs.films.catalog import CARD_IDS, catalog
        from tools.walkthroughs.films.observe import wait_loaded

        if 'card-films' in available:
            wait_loaded(camera, CARD_IDS)
        picker = catalog(camera).picker
        expected = [film.key for film in picker]
    keys = _live_picker_options(
        camera, guide, FILM_SIMULATION, camera.setting_name('UI_SETP_FILM_SIM'),
        len(expected) if expected is not None else 11, expected_keys=expected,
        indices=lambda keys: [index for index in range(len(keys))
                              if (picker is not None and
                                  picker[index].slug.startswith('card_')) == cards])
    selected = _published_snapshot(camera).popup_focused
    _press_picker_key(camera, 'back', 'the SHOOTING menu after leaving film simulation',
                          lambda page: not page.popup_open)
    with guide.step('Return to SHOOTING'):
        assert not _published_snapshot(camera).popup_open
        assert _setting_value(camera, camera.setting_name('UI_SETP_FILM_SIM')) == keys[selected]


@card_files(FILM_FILES)
@walkthrough('Choose every built-in FILM SIMULATION in the live-view picker')
def film_simulation(camera, guide):
    _film_simulation(camera, guide, cards=False)


@card_files(FILM_FILES)
@walkthrough('Choose every card FILM SIMULATION in the live-view picker')
def film_simulation_cards(camera, guide):
    _film_simulation(camera, guide, cards=True)


@walkthrough('Cancel and accept FILM SIMULATION', start_from=film_simulation)
def film_simulation_back(camera, guide):
    from .hero import _published_snapshot, _setting_value
    from .live_picker import move_to

    camera.open_menu_item(FILM_SIMULATION)
    keys = [row['value'] for row in camera.menu()['raw_items']]
    selected = _published_snapshot(camera).popup_focused
    alternate = (selected + 1) % len(keys)
    move_to(camera, alternate)
    with guide.step('Preview another film simulation'):
        assert _setting_value(camera, camera.setting_name('UI_SETP_FILM_SIM')) == keys[alternate]
    _press_picker_key(camera, 'back', 'the SHOOTING menu after canceling film simulation',
                          lambda page: not page.popup_open)
    with guide.step('BACK restores the opening film simulation'):
        assert not _published_snapshot(camera).popup_open
        assert _setting_value(camera, camera.setting_name('UI_SETP_FILM_SIM')) == keys[selected]
    camera.open_menu_item(FILM_SIMULATION)
    move_to(camera, alternate)
    _press_picker_key(camera, 'left', 'the SHOOTING menu after setting film simulation',
                          lambda page: not page.popup_open)
    with guide.step('LEFT accepts the film simulation'):
        assert not _published_snapshot(camera).popup_open
        assert _setting_value(camera, camera.setting_name('UI_SETP_FILM_SIM')) == keys[alternate]


@walkthrough('Choose every WHITE BALANCE in the live-view picker')
def white_balance(camera, guide):
    from .hero import _published_snapshot, _setting_value
    from .live_picker import move_to, stock_key, wb_keys

    expected = wb_keys(camera)
    keys = _live_picker_options(camera, guide, WHITE_BALANCE, camera.setting_name('UI_SETP_WB'),
                                len(expected), expected_keys=expected)
    selected = _published_snapshot(camera).popup_focused
    alternate = (selected + 1) % len(keys)
    move_to(camera, alternate)
    _press_picker_key(camera, 'back', 'the SHOOTING menu after leaving white balance',
                          lambda page: not page.popup_open)
    with guide.step('BACK keeps the selected white balance'):
        assert not _published_snapshot(camera).popup_open
        assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == stock_key(keys[alternate])


@walkthrough('Leave WHITE BALANCE unchanged with BACK', role='test', feature='focalized_ui')
def white_balance_back_unchanged(camera, guide):
    """BACK keeps a white balance the user chose; on the one it opened on it writes nothing."""
    from .hero import _published_snapshot, _setting_value

    from .live_picker import stock_key

    def applied():
        seen = camera.focalized_ui_menu.observed(camera.board)
        assert seen is not None
        return int(seen.applied_count)

    camera.open_menu_item(WHITE_BALANCE)
    keys = [row['value'] for row in camera.menu()['raw_items']]
    opening = keys[_published_snapshot(camera).popup_focused]
    assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == stock_key(opening)
    before = applied()
    _press_picker_key(camera, 'back', 'the SHOOTING menu after leaving white balance unchanged',
                          lambda page: not page.popup_open)
    with guide.step('BACK on the opening white balance writes nothing'):
        assert not _published_snapshot(camera).popup_open
        assert applied() == before
        assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == stock_key(opening)


@walkthrough('BACK from COLOR TEMPERATURE keeps it', role='test', feature='focalized_ui')
def white_balance_temperature_back(camera, guide):
    """Stock's WB picker commits on BACK, from the Kelvin list too: AUTO, DOWN to
    COLOR TEMPERATURE, OK, UP, DOWN, BACK, BACK leaves COLOR TEMPERATURE set
    (stock X-E2S 1.11 and X70 1.10 in the emulator)."""
    from .hero import _published_snapshot, _setting_value
    from .live_picker import move_to, stock_key

    from tools.walkthroughs.progress import TICKS_PER_SECOND

    wb = camera.setting_name('UI_SETP_WB')
    kelvin = camera.setting_name('UI_SETP_WB_KELVIN')

    def kelvin_becomes(predicate, description):
        # The preview applies on stock's task; a guest call cannot run in a wait predicate.
        for _ in range(20):
            if predicate(_setting_value(camera, kelvin)):
                return
            until = camera.board.virtual_ticks + TICKS_PER_SECOND // 10
            camera.wait_until(lambda: camera.board.virtual_ticks >= until, description,
                              until_tick=until, track_frames=False)
        assert predicate(_setting_value(camera, kelvin)), description

    camera.open_menu_item(WHITE_BALANCE)
    keys = [row['value'] for row in camera.menu()['raw_items']]
    opening = _published_snapshot(camera).popup_focused
    temperature = keys.index(3)
    move_to(camera, temperature)
    assert _setting_value(camera, wb) == 3
    page = _press_picker_key(camera, 'ok', 'the COLOR TEMPERATURE list',
                             lambda page: page.popup_open and page.popup_count != len(keys))
    original = _setting_value(camera, kelvin)
    with guide.step('Preview another color temperature and return to the original'):
        focused = page.popup_current
        page = _press_picker_key(camera, 'up', 'another color temperature',
                                 lambda page: page.popup_current != focused)
        kelvin_becomes(lambda value: value != original, 'the Kelvin preview')
        page = _press_picker_key(camera, 'down', 'the original color temperature',
                                 lambda page: page.popup_current == focused)
        kelvin_becomes(lambda value: value == original, 'the original Kelvin preview')
    page = _press_picker_key(camera, 'back', 'the WHITE BALANCE wheel after the Kelvin list',
                             lambda page: page.popup_open and page.popup_count == len(keys))
    with guide.step('BACK returns to WHITE BALANCE on COLOR TEMPERATURE'):
        assert page.popup_current == temperature
        assert _setting_value(camera, wb) == 3
    _press_picker_key(camera, 'back', 'the SHOOTING menu after the WHITE BALANCE wheel',
                      lambda page: not page.popup_open)
    with guide.step('BACK keeps COLOR TEMPERATURE, as stock does'):
        assert not _published_snapshot(camera).popup_open
        assert _setting_value(camera, wb) == 3
        assert _setting_value(camera, kelvin) == original
    camera.open_menu_item(WHITE_BALANCE)
    assert _published_snapshot(camera).popup_focused == temperature
    move_to(camera, opening)
    _press_picker_key(camera, 'back', 'the SHOOTING menu after restoring white balance',
                      lambda page: not page.popup_open)
    with guide.step('BACK on the opening white balance restores it'):
        assert _setting_value(camera, wb) == stock_key(keys[opening])


def _shift_values(camera):
    from .hero import _setting_value

    menu = camera.menu()
    assert menu['screen_kind'] == 'editor'
    values = tuple(row['current_value'] for row in menu['raw_items'])
    assert len(values) == 2
    assert values == tuple(9 - _setting_value(camera, setting) for setting in (camera.setting_name('UI_SETP_WB_TUNING_R'), camera.setting_name('UI_SETP_WB_TUNING_B')))
    return values


def _open_shift(camera):
    from .live_picker import move_to

    camera.open_menu_item(WHITE_BALANCE)
    keys = [row['value'] for row in camera.menu()['raw_items']]
    selected = keys.index(0)
    move_to(camera, selected)
    _shift_input(camera, 'right', 'the presented GL WB SHIFT grid',
                 lambda page: bool(page.editor_open))
    return selected


def _shift_published_values(camera):
    description = camera.focalized_ui_menu.describe(camera.board)
    if description is None or not description.editor or description.count != 2:
        return None
    return tuple(row.current_value for row in description.rows[:2])


def _shift_input(camera, key, description, predicate):
    from .hero import _input_presented, _session_counter_snapshot, _wait_focalized_ui_page

    before = _session_counter_snapshot(camera)
    camera.press(key, navigation=True, capture=False)
    return _wait_focalized_ui_page(camera, description,
        lambda page: _input_presented(camera, before) and predicate(page),
        session_before=before)


def _shift_press(camera, key, expected):
    return _shift_input(camera, key, 'the presented WB SHIFT coordinates',
        lambda page: bool(page.editor_open) and _shift_published_values(camera) == tuple(expected))


@walkthrough('Adjust WHITE BALANCE in the GL WB SHIFT grid', start_from=white_balance)
def white_balance_shift(camera, guide):
    from .hero import _published_snapshot, _setting_value

    selected = _open_shift(camera)
    initial = _shift_values(camera)
    with guide.step('View WB SHIFT over live view'):
        assert camera.focalized_ui_menu.open(camera.board)
        assert not camera.focalized_ui_menu.stock_shown(camera.board)
        assert _published_snapshot(camera).title.utf8 == b'WB SHIFT'
        from .shift_grid import assert_title_icon
        assert_title_icon(camera, guide)
        assert _shift_values(camera) == initial
    changed = [min(9, initial[0] + 1), min(9, initial[1] + 1)]
    _shift_press(camera, 'up', [initial[0], changed[1]])
    _shift_press(camera, 'right', changed)
    with guide.step('Move the white cursor with the d-pad'):
        assert _shift_values(camera) == tuple(changed)
        assert_title_icon(camera, guide)
    from .hero import _press_focalized_ui
    _press_focalized_ui(camera, 'back', 'WHITE BALANCE after canceling WB SHIFT',
        predicate=lambda page: page.popup_open and not page.editor_open and page.popup_focused == selected,
        settle=True)
    with guide.step('BACK restores the opening shift'):
        assert tuple(9 - _setting_value(camera, setting) for setting in (camera.setting_name('UI_SETP_WB_TUNING_R'), camera.setting_name('UI_SETP_WB_TUNING_B'))) == initial
        assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == 0
    _shift_input(camera, 'right', 'the reopened GL WB SHIFT grid',
                 lambda page: bool(page.editor_open))
    _shift_press(camera, 'up', [initial[0], changed[1]])
    _shift_press(camera, 'right', changed)
    _press_picker_key(camera, 'ok', 'SHOOTING after setting WB SHIFT',
        lambda page: not page.popup_open and not page.editor_open)
    with guide.step('MENU/OK saves the shift and returns to SHOOTING'):
        assert tuple(9 - _setting_value(camera, setting) for setting in (camera.setting_name('UI_SETP_WB_TUNING_R'), camera.setting_name('UI_SETP_WB_TUNING_B'))) == tuple(changed)
        assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == 0


def _shift_axis_options(camera, guide, axis):
    from .hero import _setting_value

    _open_shift(camera)
    values = list(_shift_values(camera))
    for target in range(-9, 10):
        while values[axis] != target:
            amount = 1 if values[axis] < target else -1
            values[axis] += amount
            key = ('right' if amount > 0 else 'left') if axis == 0 else ('up' if amount > 0 else 'down')
            _shift_press(camera, key, values)
        with guide.step('WB SHIFT ' + ('R' if axis == 0 else 'B') + f' {target:+d}', hold=.05):
            assert _shift_values(camera) == tuple(values)
            from .shift_grid import assert_title_icon
            assert_title_icon(camera, guide)
    # Stock stops at each axis bound rather than wrapping the grid cursor.
    _shift_press(camera, 'right' if axis == 0 else 'up', values)
    _press_picker_key(camera, 'ok', 'SHOOTING after setting the WB SHIFT axis',
        lambda page: not page.popup_open and not page.editor_open)
    with guide.step('Save the WB SHIFT axis'):
        assert 9 - _setting_value(camera, (camera.setting_name('UI_SETP_WB_TUNING_R'), camera.setting_name('UI_SETP_WB_TUNING_B'))[axis]) == 9


@walkthrough('Choose every WB SHIFT R value', start_from=white_balance_shift)
def white_balance_shift_red(camera, guide):
    _shift_axis_options(camera, guide, 0)


@walkthrough('Choose every WB SHIFT B value', start_from=white_balance_shift)
def white_balance_shift_blue(camera, guide):
    _shift_axis_options(camera, guide, 1)


# Stock's custom WB measurement screen (SHOOTING controller state 15).
CWB_SCENE = 0xcb


@walkthrough('Open CUSTOM WHITE BALANCE measurement', start_from=white_balance)
def white_balance_custom(camera, guide):
    """CUSTOM is measured with the shutter and BACK returns to its picker."""
    from .hero import _setting_value, _wait_focalized_ui_page
    from .live_picker import move_to

    camera.open_menu_item(WHITE_BALANCE)
    keys = [row['value'] for row in camera.menu()['raw_items']]
    custom = keys.index(1)
    focal_measurement = 'Focalized_customWbView' in camera.symbols
    move_to(camera, custom)
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: camera.focalized_ui_display.owns_display(camera.board) == focal_measurement
                      and camera.render_probe()['current_page'] == CWB_SCENE,
                      'the custom WB screen', seconds=15, track_frames=False)
    with guide.step('OK on CUSTOM opens the measurement screen'):
        assert camera.render_probe()['current_page'] == CWB_SCENE
        assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == 1
    camera.press('back', navigation=True, capture=False)
    page = _wait_focalized_ui_page(camera, 'the GL WB picker after leaving the custom WB screen',
        lambda current: camera.focalized_ui_display.owns_display(camera.board) and current.popup_open)
    with guide.step('BACK returns to the WHITE BALANCE picker'):
        assert camera.focalized_ui_display.owns_display(camera.board)
        assert page.popup_open and page.popup_current == custom
        assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == 1


def _open_custom_wb_picker(camera):
    from .hero import _page_text, _wait_focalized_ui_page
    from .menu_walk import _press_camera_contact

    _press_camera_contact(camera, 'menu')
    page = _wait_focalized_ui_page(camera, 'Shooting menu', lambda p: p.depth == 1)
    for _ in range(page.item_count):
        if _page_text(page.focused_label.utf8) == 'WHITE BALANCE':
            break
        previous = page.focused
        _press_camera_contact(camera, 'down')
        page = _wait_focalized_ui_page(camera, 'the next Shooting row',
                                       lambda p: p.focused != previous)
    assert _page_text(page.focused_label.utf8) == 'WHITE BALANCE'
    _press_camera_contact(camera, 'ok')
    page = _wait_focalized_ui_page(camera, 'the White Balance picker', lambda p: p.popup_open)
    while page.popup_current != 1:
        previous = page.popup_current
        _press_camera_contact(camera, 'down')
        page = _wait_focalized_ui_page(camera, 'the next White Balance value',
                                      lambda p: p.popup_current != previous)


@needs_linked('Focalized_directCustomWbOpen', 'FM_FocalHost_release')
@walkthrough('Custom white balance leaves the stock menu closed', role='test',
             feature='focalized_ui')
def cursor_free_custom_wb(camera, guide):
    from tools.walkthroughs.call_trace import CallTrace
    from .hero import _wait_focalized_ui_page
    from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive

    def calibration_page(scene, description):
        return _wait_focalized_ui_page(camera, description, lambda page:
            page.text(page.title) == 'CUSTOM WHITE BALANCE' and
            camera.render_probe()['current_page'] == scene)

    # The default scene gives stock an UNDER reading. Keep the mean at
    # neutral gray and leave detail in live view around the gray card.
    with guide.fixture('A gray card between darker and lighter gray strips'):
        row = b''.join(bytes([level]) * (153 * 3) for level in (80, 96, 128, 128, 128, 128, 160, 176))
        camera.set_scene_rgb(1224, 816, row * 816)
    release = camera.symbols['FM_FocalHost_release']
    with _require_stock_cursor_inactive(camera, direct_wb=True), CallTrace(camera, {'release': release}) as output:
        with guide.step('Start Custom WB from the shooting display'):
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
        _open_custom_wb_picker(camera)
        target = camera.catalog.entry['id']
        measurement = camera.symbols['ui_rec_cwb_candidate']
        for action in ('cancel', 'shift', 'retry', 'accept'):
            _press_camera_contact(camera, 'ok')
            calibration_page(CWB_SCENE, 'the FocalUI white balance measurement screen')
            if action == 'cancel':
                with guide.step('FocalUI frames the white balance target'):
                    assert camera.word('Focalized_sessionPhase') == 2
            if action == 'shift':
                with guide.step('Open Custom White Balance Shift in FocalUI'):
                    _press_camera_contact(camera, 'ok')
                    _wait_focalized_ui_page(camera, 'the FocalUI Custom WB Shift grid',
                                            lambda p: p.popup_open and p.editor_open)
            end_key = 'back'
            if action in ('retry', 'accept'):
                # The measurement page can appear before Fuji accepts a new shutter edge.
                camera.wait_until(lambda: camera.render_probe()['ui_idle'],
                                  'the custom WB controller to accept the shutter',
                                  seconds=2, track_frames=False)
                stage = camera._shutter_stages()
                with CallTrace(camera, {'REC_CWB_START': measurement}) as shutter:
                    with guide.action(capture=False):
                        try:
                            stage('half_press')
                            stage('full_press')
                            camera.advance(17_000_000)
                            assert shutter.calls, 'The shutter did not trigger Fuji’s WB measurement'
                        finally:
                            stage('released')
                            camera.input_index = None
                assert camera.word('Focalized_sessionPhase') == 2, 'The shutter closed the FocalUI session'
                assert camera.focalized_ui_display.owns_display(camera.board)
                if target == 'xe2-411':
                    # This body reaches Fuji's measurement routine in the emulator.
                    # The measurement remains pending in the emulator.
                    guide.report['custom_wb'] = {'returned_from_back': True, 'measurement_requested': True}
                    assert not output.calls, output.report()
                    return
                calibration_page(CWB_SCENE + 1, 'the FocalUI result screen')
                if action == 'accept':
                    end_key = 'ok'
                else:
                    with guide.step('FocalUI offers Retry and Set for the measured result'):
                        assert camera.focalized_ui_display.owns_display(camera.board)
                    _press_camera_contact(camera, 'back')
                    calibration_page(CWB_SCENE, 'FocalUI measurement after retry')
            _press_camera_contact(camera, end_key)
            _wait_focalized_ui_page(camera, 'FocalUI returns to the selected WB option',
                                    lambda p: p.popup_open and p.popup_current == 1)
        assert not output.calls, output.report()
        _press_camera_contact(camera, 'back')
        _wait_focalized_ui_page(camera, 'White Balance picker closes', lambda p: not p.popup_open)
        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                          'live view after leaving FocalUI', seconds=7, track_frames=False)
        with guide.step('Custom WB returns to FocalUI with the stock menu closed'):
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']


@needs_linked('Focalized_directCustomWbOpen', 'FM_FocalHost_release')
@walkthrough('Custom white balance shows exposure limits in FocalUI', role='test',
             feature='focalized_ui')
def custom_wb_exposure_limits(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.call_trace import CallTrace
    from .hero import _wait_focalized_ui_page
    from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive

    # The unnamed actions 12 and 14 flank the same block on each body.
    actions = (camera.symbols['ui_machine_22_action_10'] + 0x30,
               camera.symbols['ui_machine_22_action_16'] - 0x60)

    def expect_status(message):
        _wait_focalized_ui_page(camera, message, lambda page:
            page.text(page.title) == 'CUSTOM WHITE BALANCE' and
            page.text(page.focused_label) == message)
        assert camera.focalized_ui_display.owns_display(camera.board)

    framing = 'Aim at a neutral target and press the shutter'
    release = camera.symbols['FM_FocalHost_release']
    with _require_stock_cursor_inactive(camera, direct_wb=True), CallTrace(camera, {'release': release}) as output:
        _open_custom_wb_picker(camera)
        _press_camera_contact(camera, 'ok')
        expect_status(framing)
        # The emulator can run Fuji's completion actions deterministically.
        # The exposure result is injected through those actions.
        for action, result, message, key in (
            (actions[0], 0x3d, 'Target is too bright', 'ok'),
            (actions[1], 0x3e, 'Target is too dark', 'back'),
        ):
            with guide.step(message):
                assert guest_call(camera.board, action) == result
                expect_status(message)
            _press_camera_contact(camera, key)
            if key == 'ok':
                expect_status(framing)
                assert camera.render_probe()['current_page'] == CWB_SCENE
        with guide.step('Back returns to the selected White Balance option'):
            _wait_focalized_ui_page(camera, 'the White Balance picker',
                                    lambda p: p.popup_open and p.popup_current == 1)
            assert camera.focalized_ui_display.owns_display(camera.board)
        assert not output.calls, output.report()
