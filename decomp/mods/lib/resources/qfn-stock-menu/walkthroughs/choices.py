"""Apply every curated value and illustrate each appended Q display."""
from pathlib import Path
from functools import lru_cache
from fujimod.walkthroughs import ref, walkthrough
from emulator.viewer.x70_110.input_readiness import record_parameters_pending
from tools.walkthroughs.target import firmware_id
from tools.walkthroughs.stock_settings import value as stock_value


def _record_parameters_pending(camera):
    """The X70 adapter reads its located REC parameter frame; native cameras
    read the firmware plan's UI readiness that their REC return waits on."""
    if camera.catalog.firmware_id == 'x70-110':
        return record_parameters_pending(camera.board)
    from tools.bringup.ui_readiness import transition_state
    return transition_state(camera.board.read_memory, camera.plan['ui_readiness'])['pending']


def _fn_route(target):
    """FUNCTION (Fn) SETTING: the stock row whose list edits UI_SETP_FUNCBUTTON,
    its menu, and the Fn button list it opens, from the target's menu graph."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    stock = StockInputs(target)
    graph, setting = stock.graph, stock.fact('menu_setting_names')['UI_SETP_FUNCBUTTON']
    rows = [(pointer, row) for pointer, node in graph.nodes.items() for row in node['rows']
            if row['child'] in graph.nodes and graph.nodes[row['child']]['setting'] == setting]
    assert len(rows) == 1, ('The stock menu graph must open one Fn setting list', target, len(rows))
    pointer, row = rows[0]
    code = graph.nodes[pointer]['code']
    assert graph.roots[code] == pointer, 'The Fn setting row must sit in a stock root menu'
    tab_root = str(code) in stock.fact('menu_routes')['root_routes']
    return code, row['key'], graph.nodes[row['child']]['code'], tab_root


_FN_MENU, _FN_KEY, _FN_BUTTONS, _FN_IN_TAB = _fn_route(firmware_id())
button_dial = ref(menu=_FN_MENU)
function_setting = ref(menu=_FN_MENU, key=_FN_KEY)


@lru_cache(maxsize=None)
def _choice_keys(target, identifier):
    action = next(action for action in catalog(target) if action['id'] == identifier)
    return tuple(value['key'] for value in action['values'])


def _iso_context(camera, guide, index):
    # Plain AUTO uses stock mode 0x20; P/S/A/M use automatic profiles.
    # DRIVE key 13 selects that mode; key 0 returns to ordinary stills.
    target = camera.inventory.manifest['target']
    keys = _choice_keys(target, 'iso')
    assert len(keys) == camera.inventory.items[camera.symbols['qfn_stock_iso']]['choice_capacity']
    automatic = keys[index] == 0
    base = camera.symbols['ui_input_settings']

    def in_mode():
        mode = camera.word(base)
        return mode == 0x20 if automatic else mode in (0x21, 0x22, 0x23, 0x24)

    if in_mode():
        return
    camera.return_to_shooting()
    # Enter the real stock ADV mode. A default filter that requires an
    # unsupported raster law must remain a failing native AUTO check.
    from tools.walkthroughs.drive import choose_focal_drive, focal_drive_picker
    if focal_drive_picker(camera):
        choose_focal_drive(camera, 13 if automatic else 0, in_mode,
                           'stock record mode for the ISO choice')
    else:
        camera.press('drive', navigation=True)
        # DRIVE is a native category rail. Its live cursor points at the
        # category's value popup, so its value key is not the DRIVE key.
        # Root 0x80 maps ADV. (key 13) to UI_SETP_ADV_FILTER and SINGLE (key 0)
        # to UI_SETP_ONESHOT; their IDs are the selected firmware's.
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
        ids = {name: code for code, name in StockInputs(target).setting_names.items()}
        row = ids['UI_SETP_ADV_FILTER' if automatic else 'UI_SETP_ONESHOT']
        camera.until('down', lambda menu: menu['setting_id'] == row, 18)
        camera.wait_until(lambda: not record_parameters_pending(camera.board),
            'DRIVE preview transition', seconds=15)
        camera.press('menu')
    camera.return_to_shooting()
    camera.wait_until(in_mode,
        'stock record mode for the ISO choice', seconds=15)
    # A stock mode transition can coerce ISO to its preferred automatic
    # value. Prime a different native value so the tested choice must commit.
    iso_values = next(action['values'] for action in catalog(target) if action['id'] == 'iso')
    prime = next(index for index, value in enumerate(iso_values) if value['number'] == 400)
    _open_picker(camera,'qfn_stock_iso', interactive=True)
    with guide.step('Choose ISO 400'):
        _select(camera, prime)
    camera.press('menu')
    camera.verify_option('qfn_stock_iso', prime,
        lambda camera, guide: _readback(camera, guide, 'qfn_stock_iso', prime))
    assert in_mode()


@lru_cache(maxsize=None)
def _flash_requirements(target):
    """FACE DETECTION and RED EYE REMOVAL: the stock root-menu rows whose lists
    edit UI_SETP_FACEDETECT and UI_SETP_RED_EYE, from the target's menu graph."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    stock = StockInputs(target)
    graph, settings = stock.graph, stock.fact('menu_setting_names')
    def row(name):
        rows = [(node['code'], row['key']) for pointer, node in graph.nodes.items()
                if 0 <= node['code'] < len(graph.roots) and graph.roots[node['code']] == pointer
                for row in node['rows'] if row['child'] in graph.nodes
                and graph.nodes[row['child']]['setting'] == settings[name]]
        assert len(rows) == 1, ('One stock root menu row must open', name, rows)
        return rows[0]
    return row('UI_SETP_FACEDETECT'), row('UI_SETP_RED_EYE')


def _flash_context(camera, guide, index):
    from tools.walkthroughs.navigation import select_value
    # Matching stock ui_setting_availability, setting 0x2d0: red-eye
    # variants require both Face Detection and Red Eye Removal enabled.
    target = camera.inventory.manifest['target']
    key = _choice_keys(target, 'flash')[index]
    face, red_eye = _flash_requirements(target)
    camera.return_to_shooting()
    for (menu, row), value in ((face, 0), (red_eye, 0 if key in (4,5,6,8) else 1)):
        reference = ref(menu=menu, key=row)
        camera.open_menu_item(reference)
        with guide.step(t'Choose {reference}'):
            select_value(camera, value)
        camera.press('menu')
        camera.return_to_shooting()


@lru_cache(maxsize=None)
def _press_control(target):
    """The body's enrolled push contact, which opens a bound Fn-only picker."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    stock = StockInputs(target)
    rows = [row for row in stock.controls()['controls']
            if row.get('action') == 'press' and row['id'] in stock.profile['binding_controls']]
    assert len(rows) == 1, ('The binding profile must enroll one push control', rows)
    return rows[0]


@lru_cache(maxsize=None)
def _filter_dial(target):
    """The body position control and position that send stock
    KEY_ADVANCE_FILTER_MODE, as (control, position id, position index);
    None when advanced filters are not a physical position (X70 DRIVE)."""
    from fujimod.emulator.catalog import resolve_firmware
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    stock = StockInputs(target)
    notches = [(row['id'], notch) for row in stock.controls()['controls']
               if row['kind'] == 'position' for notch, key in enumerate(row['notches'])
               if key['name'] == 'KEY_ADVANCE_FILTER_MODE']
    if not notches:
        return None
    assert len(notches) == 1, ('One position control must send the advanced filter key', notches)
    (control, notch), = notches
    index = stock.catalog_position(control, notch)
    body = resolve_firmware(target)['physical_controls']['controls'][control]
    return control, body['positions'][index]['id'], index


def _assign_picker(camera, guide, item):
    if 'fn' in camera.inventory.items[camera.symbols[item]]['surfaces']:
        _assign_fn(camera, guide, item)
        return
    from decomp.mods.controls.walkthroughs.picker import choose_row
    target = camera.inventory.manifest['target']
    action = item.removeprefix('qfn_stock_')
    option = next(index for index, row in enumerate(catalog(target), 1) if row['id'] == action)
    control_row = 'bindings_row_' + _press_control(target)['id']
    camera.open_menu_item(control_row)
    choose_row(camera, guide, control_row, option, 'Choose '+next(
        row['label'] for row in catalog(target) if row['id'] == action))
    camera.return_to_shooting()


def _open_picker(camera, item, *, interactive=False):
    """Open the picker the item's assigned control shows, stock's or Focalized UI's."""
    declaration = camera.inventory.items[camera.symbols[item]]
    if camera.menu_active() and camera.function_shows(item):
        # A committed stock picker can remain visible after its Fn input session
        # ended. Close that readback before asking the binding to open it again.
        focal = camera.focalized_ui_menu
        if (not interactive or focal is not None and focal.open(camera.board)
                or camera.word(camera.inventory.qfn['session'])
                == camera.catalog.data['observation']['fn_assignment_session']):
            return
        camera.press('back')
        camera.return_to_shooting()
    control = (None if 'fn' in declaration['surfaces'] else
               _press_control(camera.inventory.manifest['target'])['control_id'])
    camera.open_function_picker(camera.function_picker(item), control)
    assert camera.function_shows(item), (item, camera.menu())


def _select(camera, value, *, capture=True):
    menu = camera.menu()
    # Native navigation skips hidden and disabled rows, including the hidden
    # blank choice in Fn. Raw descriptor indices do not measure input steps.
    rows = [row for row, status in zip(menu['raw_items'], menu['item_statuses'])
            if status < 2]
    current = next(index for index, row in enumerate(rows) if row['index'] == menu['cursor'])
    target = next(index for index, row in enumerate(rows) if row['value'] == value)
    if menu['wraps_navigation']:
        count = len(rows)
        up = (current - target) % count
        down = (target - current) % count
        direction = 'up' if up <= down else 'down'
        steps = min(up, down)
    else:
        direction = 'up' if target < current else 'down'
        steps = abs(target - current)
    if capture:
        camera.until(direction,
                     lambda menu: menu['selected_item']['value'] == value,
                     steps)
        return
    for _ in range(steps):
        before = camera.menu()['selected_item']['value']
        camera.press(direction, navigation=True, capture=False)
        camera.wait_until(lambda: camera.menu()['selected_item']['value'] != before,
                          'native focus-assist selection', seconds=5)
    assert camera.menu()['selected_item']['value'] == value


def _assign_fn(camera, guide, item):
    if _FN_IN_TAB:
        with guide.step(t'Choose {function_setting.path()}'):
            camera.select_menu_item(function_setting)
    else:
        with guide.step(t'Choose {button_dial.path()}'):
            camera.select_menu_item(button_dial)
        camera.open_menu_item(button_dial)
        with guide.step(t'Choose {function_setting}'):
            camera.select_menu_item(function_setting)
    camera.open_menu_item(function_setting)
    button = camera.function_button_selector
    with guide.step('Choose the function button'):
        _select(camera, button)
    camera.open_menu_item(ref(menu=_FN_BUTTONS, key=button, via=function_setting))
    with guide.step(t'Choose {ref(menu=item)}'):
        _select(camera, camera.assignment_key(item))
    camera.press('menu')
    camera.return_to_shooting()


def _assign_q(camera, guide, item):
    camera.return_to_shooting()
    with guide.step('Press and hold Q'):
        assert camera.session.sample(False)['ui']['mode'] == 3
    camera.hold_until('q', lambda menu: menu['pointer'] == camera.address('edit_quick_menu'))
    with guide.step('Choose row 2, column 4'):
        camera.select_q_tile(2, 4)
        assert camera.menu()['selected_item']['value'] == 7
    camera.press('menu')
    with guide.step(t'Choose {ref(menu=item)}'):
        _select(camera, camera.assignment_key(item))
    camera.press('menu')
    assert camera.q_assignment(7) == item
    camera.return_to_shooting()


def _readback(camera, guide, item, index, *, keep_open=False):
    with guide.step('View the setting in shooting'):
        camera.return_to_shooting()
        assert not camera.menu_active()
        # return_to_shooting can return without sampling; the cached state
        # may still hold the Q screen's mode, so read the mode fresh.
        assert camera.session.sample(False)['ui']['mode'] == 3
        if item == 'qfn_stock_shutter_speed':
            action = next(action for action in catalog(camera.inventory.manifest['target'])
                          if action['id'] == 'shutter_speed')
            value = action['values'][index]
            mode = camera.word(camera.symbols['ui_input_settings'])
            automatic = value['number'] == 0
            assert mode in ((0x21,0x23) if automatic else (0x22,0x24)), (index,mode)
            if not automatic:
                observed = camera.catalog.data['observation']
                speed = camera.word(observed['shutter_speed'])
                expected = observed['shutter_numeric_codes'].get(str(value['number']))
                if expected is not None:
                    assert speed == expected, (index,speed,expected)
                else:
                    # T retains an adjustable numeric exposure; stock S-mode
                    # B uses the 30-second input while the flagged action is B.
                    assert value['text'] in ('T','B'), value
                    assert (13 <= speed <= 74 if value['text'] == 'T' else speed == 13), (index,speed)
        if item == 'qfn_stock_aperture':
            mode = camera.word(camera.symbols['ui_input_settings'])
            assert mode in ((0x21,0x22) if index == 0 else (0x23,0x24)), (index,mode)
            if index:
                # Matching 0x8fcda4 writes the kept A-mode aperture step.
                # The linked ring list runs f/16 (16) through f/2.8 (1).
                count = camera.inventory.items[camera.symbols[item]]['choice_capacity']
                step = camera.word(camera.catalog.data['observation']['aperture_step']) & 0xff
                assert step == count-index, (index,step)
        if item == 'qfn_stock_drive':
            firmware = inputs(camera.inventory.manifest['target'])
            action = next(action for action in catalog(camera.inventory.manifest['target']) if action['id'] == 'drive')
            value = action['values'][index]
            mode = camera.word(camera.symbols['ui_input_settings'])
            if value.get('mode_setting'):
                table = firmware.fact('menu_symbol_tables')['code'][str(value['mode_setting'])]
                assert mode == firmware.word(table['address']+value['mode_key']*16+8), (index,mode)
            elif value['apply_key'] == 13:
                assert mode == 0x20, (index,mode)
            else:
                table = firmware.fact('menu_symbol_tables')['code'][str(action['setting'])]
                expected = firmware.word(table['address']+value['apply_key']*16+8)
                # Matching shared_ui_input_settings.cont_mode, static assertion
                # in ui_input_settings.h: offset 0x10 in X70 1.10.
                observed = stock_value(camera, 'cont_mode')
                assert observed == expected, (index,observed,expected)
        if item == 'qfn_stock_focus_mode':
            # Values are the selector positions S, C and M: AF-S, AF-C, MF.
            mode = ('afs', 'afc', 'mf')[index]
            observation = camera.catalog.data['observation']
            if 'focus_mode' in observation:
                # Matching X70 ui_name_mode_focus (0x8b8fc8): MF is 0, AF-S is
                # 1..4 and AF-C is 5..8, including each retained area mode.
                address = observation['focus_mode']
                modes = {'afs': range(1,5), 'afc': range(5,9), 'mf': (0,)}
            else:
                # Native catalogs locate the stock focus mode and its values.
                address, modes = observation['photos']['focus']['address'], observation['photos']['focus']['modes']
            focus = camera.word(address)
            assert focus in modes[mode], (index, focus)
    # Opening Fn reads the stock action's current value after native Apply
    # and after the controller's full backup/input promotion. Merely retaining
    # a staged Q key cannot satisfy this readback.
    with guide.step('Open the committed choice'):
        _open_picker(camera,item)
        assert camera.menu_active()
        menu = camera.menu()
        assert camera.function_shows(item), (item, menu['setting_id'])
        assert menu['selected_item']['value'] == index, (item, index, menu['selected_item']['value'])
    if not keep_open:
        with guide.step('Press DISP/BACK to return to shooting'):
            camera.press('back')
        camera.return_to_shooting()
        assert not camera.menu_active()


def _mf_assist_readback(camera, guide, item, index):
    with guide.step('Return to shooting after applying MF ASSIST'):
        camera.return_to_shooting()
        assert not camera.menu_active()
        assert camera.session.sample(False)['ui']['mode'] == 3
        assert not _record_parameters_pending(camera)
    _open_picker(camera, item)
    with guide.step('View the committed choice'):
        menu = camera.menu()
        assert camera.function_shows(item), (item, menu['setting_id'])
        assert menu['selected_item']['value'] == index, (item, index, menu['selected_item']['value'])
    camera.press('back', navigation=True, capture=False)
    camera.return_to_shooting()
    assert not camera.menu_active()
    assert camera.session.sample(False)['ui']['mode'] == 3


def _prepare_context(camera, guide, name):
    if name in ('mf_assist_and_peaking', 'drive'):
        with guide.step('Select manual focus'):
            camera.set_focus_mode('mf')
    if name == 'rec_adv_mode_filter':
        target = camera.inventory.manifest['target']
        dial = _filter_dial(target)
        if dial is not None:
            # Advanced filters are a mode-dial position on this body.
            control, position, index = dial
            with guide.step(f'Turn the {control.replace("_", " ")} to {position}'):
                camera.move_position(control, index)
            camera.return_to_shooting()
            return
        values = next(action['values'] for action in catalog(target) if action['id'] == 'iso')
        automatic = next(index for index, value in enumerate(values) if value['key'] == 0)
        _assign_picker(camera, guide, 'qfn_stock_iso')
        _iso_context(camera, guide, automatic)
    if name == 'wb_kelvin':
        target = camera.inventory.manifest['target']
        actions = catalog(target)
        kelvin = next(action for action in actions if action['id'] == name)
        wb = next(action for action in actions if action['id'] == 'white_balance')
        # The WHITE BALANCE key whose row opens the color temperature setting.
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
        graph = StockInputs(target).graph
        keys = {row['key'] for node in graph.nodes.values() if node['setting'] == wb['setting']
                for row in node['rows']
                if row['child'] in graph.nodes and graph.nodes[row['child']]['setting'] == kelvin['setting']}
        assert len(keys) == 1, ('WHITE BALANCE must open color temperature from one key', keys)
        index = next(index for index, value in enumerate(wb['values']) if value['key'] in keys)
        item = 'qfn_stock_white_balance'
        _assign_picker(camera, guide, item)
        _open_picker(camera, item, interactive=True)
        with guide.step('Choose color temperature white balance'):
            _select(camera, index)
        camera.press('menu')
        camera.verify_option(item,index,
            lambda camera,guide:_readback(camera,guide,item,index))


def _run(camera, guide, name, *, indices=None, prepared=False):
    item = 'qfn_stock_'+name
    declaration = camera.inventory.items[camera.symbols[item]]
    count = declaration['choice_capacity']
    assert not prepared or name in ('mf_assist_and_peaking', 'rec_adv_mode_filter')
    if not prepared:
        _prepare_context(camera, guide, name)
        _assign_picker(camera, guide, item)
    _open_picker(camera,item, interactive=True)
    entry = camera.menu()['selected_item']['value']
    # Start with a different value so the default earns a real commit too.
    if indices is None:
        indices = [(entry+offset)%count for offset in range(1, count+1)]
    else:
        assert all(0 <= index < count for index in indices)
        if name in ('mf_assist_and_peaking', 'rec_adv_mode_filter') and len(indices) == 1 and indices[0] == entry:
            prime = (entry + (1 if name == 'rec_adv_mode_filter' else 2)) % count
            _open_picker(camera, item)
            with guide.step(f'Choose value {prime+1}'):
                _select(camera, prime)
                assert camera.menu()['selected_item']['value'] == prime
            camera.press('menu')
            camera.verify_option(item, prime,
                lambda camera, guide: _readback(camera, guide, item, prime, keep_open=True))
    if name == 'iso':
        # Keep every compiled choice required. Plain AUTO uses a separate
        # native mode, so its hardware boundary cannot hide AUTO1/2/3.
        keys = _choice_keys(camera.inventory.manifest['target'], 'iso')
        indices.sort(key=lambda index: keys[index] == 0)
    if name == 'drive':
        # Exercise every mode. Keep the ADV category's default-filter raster
        # boundary last so it cannot hide the independent drive-category checks.
        values = next(action['values'] for action in catalog(camera.inventory.manifest['target'])
                      if action['id'] == 'drive')
        indices.sort(key=lambda index: values[index]['apply_key'] == 13)
    if name in _split_value_actions and entry in indices:
        indices.remove(entry)
        indices.append(entry)
    for index in indices:
        if name == 'iso':
            _iso_context(camera, guide, index)
        if name == 'flash':
            _flash_context(camera, guide, index)
        _open_picker(camera,item, interactive=True)
        if name == 'flash' and camera.menu()['selected_item']['value'] == index:
            menu = camera.menu()
            prime = next(row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses'])
                         if row['value'] != index and status < 2)
            _select(camera, prime)
            camera.press('menu')
            camera.return_to_shooting()
            _open_picker(camera, item, interactive=True)
        if name == 'mf_assist_and_peaking':
            _select(camera, index, capture=False)
            camera.press('menu', capture=False)
            verify = lambda camera, guide, index=index: _mf_assist_readback(
                camera, guide, item, index)
        else:
            with guide.step(f'Choose value {index+1}'):
                _select(camera, index)
                assert camera.menu()['selected_item']['value'] == index
            camera.press('menu')
            verify = lambda camera, guide, index=index: _readback(
                camera, guide, item, index, keep_open=True)
        camera.verify_option(item, index,
            verify)
    if name == 'mf_assist_and_peaking':
        assert not camera.menu_active()
        assert camera.session.sample(False)['ui']['mode'] == 3
    else:
        camera.return_to_shooting()


def _run_q(camera, guide, name):
    item = 'qfn_stock_'+name
    _assign_q(camera,guide,item)
    camera.press('q',navigation=True)
    camera.select_q_tile(2,4)
    entry = camera.q_preview(item)
    count = camera.inventory.items[camera.symbols[item]]['choice_capacity']
    # The prerequisite applies every choice. Q must separately illustrate
    # every staged tile value, then prove a changed value commits through Q.
    for offset in range(count):
        index = (entry+offset)%count
        for _ in range(count+1):
            current = camera.q_preview(item)
            if current == index:
                break
            camera.dial(1 if index > current else -1)
        else:
            raise AssertionError(('Choice not reachable in Q',name,index))
        with guide.step(f'Value {index+1} in Q'):
            assert camera.q_preview(item) == index
    assert index != entry
    with guide.step('Press Q to apply and return to shooting'):
        camera.press('q')
    camera.verify_option(item,index,
        lambda camera,guide: _readback(camera,guide,item,index))


def _q_guide(name,label,parent):
    @walkthrough(f'View every {label} value in Q',start_from=parent)
    def run(camera,guide):
        _run_q(camera,guide,name)
    run.__name__ = name+'_q'
    return run


def _mf_assist_setup_guide():
    @walkthrough('Select manual focus and assign MF ASSIST AND PEAKING to the function button')
    def run(camera, guide):
        _prepare_context(camera, guide, 'mf_assist_and_peaking')
        _assign_picker(camera, guide, 'qfn_stock_mf_assist_and_peaking')
    run.__name__ = 'mf_assist_setup'
    return run


def _rec_adv_mode_filter_setup_guide():
    title = ('Prepare ISO and the function button for advanced filters'
             if _filter_dial(firmware_id()) is None
             else 'Turn the mode dial to advanced filters and prepare the function button')
    @walkthrough(title)
    def run(camera, guide):
        _prepare_context(camera, guide, 'rec_adv_mode_filter')
        _assign_picker(camera, guide, 'qfn_stock_rec_adv_mode_filter')
    run.__name__ = 'rec_adv_mode_filter_setup'
    return run


def _guide(name, label, index=None, *, start_from=None, indices=None, guide_name=None):
    selected = [index] if index is not None else indices
    if index is not None:
        title = f'Choose {label} value {index+1}'
    elif indices is None:
        title = f'Choose every {label} value'
    else:
        title = f'Choose {label} values {indices[0]+1}–{indices[-1]+1}'

    @walkthrough(title, start_from=start_from)
    def run(camera, guide):
        _run(camera, guide, name, indices=None if selected is None else list(selected),
             prepared=start_from is not None)
    run.__name__ = guide_name or name + ("_values" if index is None else f'_value_{index+1:02}')
    return run


# The same declaration table grows bindings, saved vocabulary, native Q/Fn
# choices and guides. No availability-filtered subset or handwritten counts.
import sys
from decomp.mods.lib.resources.stock_choices import curated as catalog, inputs
from decomp.mods.lib.resources.stock_assignment_catalog import added_surfaces
from tools.walkthroughs.target import firmware_id
_mf_assist_setup = None
if firmware_id() == 'x70-110':
    _mf_assist_setup = _mf_assist_setup_guide()
    globals()[_mf_assist_setup.__name__] = _mf_assist_setup
_split_value_actions = {
    'aperture', 'drive', 'exposure_compensation', 'film_simulation',
    'flash_com', 'iso', 'rec_adv_mode_filter', 'shutter_speed', 'wb_kelvin', 'wb_tuning_b',
    'wb_tuning_r',
}
_value_chunk_size = 6
_split_value_ranges = {
    'aperture': {(0, 6), (6, 12)},
    'drive': {(6, 10)},
    'exposure_compensation': {(12, 18)},
    'iso': {(0, 6), (6, 12), (12, 18), (18, 24)},
    'wb_kelvin': {(0, 6), (6, 12), (12, 18), (18, 24), (24, 30)},
}
for _action in catalog(firmware_id()):
    _name, _label = _action['id'], _action['label']
    _q_parent = None
    if _name == 'flash' or (_name == 'mf_assist_and_peaking' and firmware_id() == 'x70-110'):
        for _index in range(len(_action['values'])):
            _parent = _guide(_name, _label, _index,
                             start_from=_mf_assist_setup if _name == 'mf_assist_and_peaking' else None)
            globals()[_parent.__name__] = _parent
    elif _name == 'rec_adv_mode_filter':
        _setup = _rec_adv_mode_filter_setup_guide()
        globals()[_setup.__name__] = _setup
        for _index in range(len(_action['values'])):
            _parent = _guide(_name, _label, _index, start_from=_setup)
            globals()[_parent.__name__] = _parent
            if _index == 0:
                _q_parent = _parent
    elif _name in _split_value_actions:
        _parent = None
        for _first in range(0, len(_action['values']), _value_chunk_size):
            _stop = min(_first + _value_chunk_size, len(_action['values']))
            _split = (_first, _stop) in _split_value_ranges.get(_name, set())
            _ranges = ([(part_first, min(part_first+3, _stop))
                        for part_first in range(_first, _stop, 3)] if _split
                       else [(_first, _stop)])
            for _part_first, _part_stop in _ranges:
                if _split:
                    _guide_name = f'{_name}_values_{_part_first+1:02}_{_part_stop:02}'
                else:
                    _number = _first // _value_chunk_size + 1
                    _guide_name = _name + '_values' if _number == 1 else f'{_name}_values_{_number:02}'
                _parent = _guide(_name, _label,
                    indices=tuple(range(_part_first, _part_stop)), guide_name=_guide_name)
                globals()[_guide_name] = _parent
                if _first == 0 and _part_first == 0:
                    _q_parent = _parent
    else:
        _parent = _guide(_name,_label)
        globals()[_name+'_values'] = _parent
    if 'q' in added_surfaces(inputs(firmware_id()),_action):
        globals()[_name+'_q'] = _q_guide(_name,_label,_q_parent or _parent)
del _action, _name, _label, _parent
