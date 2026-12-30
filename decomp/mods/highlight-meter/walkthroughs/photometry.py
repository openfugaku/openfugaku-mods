"""Native photometry selection, RAW availability, Fn and Q displays."""
from importlib import import_module
import struct

from emulator.viewer.x70_110.focalized_ui_menu import Q_PAGE_ASSIGNMENT
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.function import confirm_function_assignment, hold_function_assignment
from tools.walkthroughs.menu_frames import gl_shown
from tools.walkthroughs.menu_labels import new_style, open_value, select_reference
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.per_theme import for_stock_style
from tools.walkthroughs.target import stock_setting_ids


PHOTOMETRY = ref(menu='ui_photometry_picker_node')
LABELS = ('MULTI', 'SPOT', 'AVERAGE', 'HIGHLIGHT', 'RAW HIGHLIGHT')
QUALITY = ref(menu='ui_shooting_menu_node', key=0x3d)
QUALITY_LABELS = {0:'FINE',1:'NORMAL',2:'FINE+RAW',3:'NORMAL+RAW',4:'RAW',6:'MAX'}


def _assignment_selector(camera,stock,node):
    """Observe the installed assignment clone through its verified root word."""
    root=stock.symbol('menu_tree_roots')+stock.native_node(node)[0]*4
    patches=[word for word in camera.inventory.manifest['words']
             if int(word['address'],0)==root]
    if patches:
        patch,=patches
        assert patch['kind']=='word' and patch['mod']=='lib-resources/qfn-native'
        assert int(patch['old'],0)==node
        expected=int(patch['new'],0)
    else:
        expected=node
    observed=camera.word(root)
    assert observed==expected,('Assignment root not installed',hex(root),hex(observed),hex(expected))
    return observed


def _contract(camera):
    """Read checked ROM contracts and observe installed assignment roots."""
    from decomp.mods.lib.resources import stock_assignment_catalog
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    from decomp.mods.lib.resources.stock_choices import rows
    photometry_target = import_module('decomp.mods.lib.exposure.exr2.added-photometry.photometry_target')
    firmware=camera.catalog.firmware_id
    previous=getattr(camera,'_highlight_photometry_contract',None)
    if previous and previous['firmware']==firmware:
        return previous
    stock=StockInputs(firmware)
    assert camera.inventory.manifest['firmware_sha256']==stock.entry['source']['sha256']
    proof = None
    if firmware in photometry_target.TARGETS:
        _, proof = photometry_target.checked_tables(stock)
        setting = proof['setting']
        live = proof['scalar']['address']
    else:
        metadata = picker(camera)
        setting = metadata['setting']
        live = metadata['value_address']
    symbols=('ui_photometry_picker_node','ui_photometry_fn_picker_node','ui_photometry_q_picker_node')
    nodes={name:stock.symbol(name) for name in symbols}
    for name,address in nodes.items():
        assert camera.symbols[name]==address
        assert address in camera.inventory.native_by_node, ('Missing compiled native photometry declaration',name)
        metadata=camera.inventory.native_by_node[address]
        assert metadata['setting']==setting
        assert metadata['value_address']==live, ('Native photometry metadata needs selected scalar producer',name,metadata['value_address'],live)
    def opener(parent,child):
        found=[r['key'] for r in rows(stock,stock.native_node(stock.symbol(parent))) if r['child']==child]
        assert len(found)==1,(parent,child,found)
        return ref(menu=parent,key=found[0])
    primary=opener('ui_shooting_menu_node',nodes[symbols[0]])
    quality=opener('ui_shooting_menu_node',stock.symbol('ui_jpeg_quality_menu_node'))
    selector=stock.symbol('ui_qfn_fn_assignment_node')
    fnroots={i for i,pointer in enumerate(stock.graph.roots) if pointer==nodes[symbols[1]]}
    routes=stock_assignment_catalog.fn_routes(stock)
    fnkeys=[key for key,roots in routes.items() if fnroots.intersection(roots)]
    assert len(fnkeys)==1,(firmware,fnroots,fnkeys)
    # Join Q catalog key -> stored operation -> this real slot's assignment key.
    catalog=stock.native_node(stock.symbol('ui_qfn_catalog_node'))
    qrows=[r for r in rows(stock,catalog) if r['child']==nodes[symbols[2]]]
    assert len(qrows)==1
    tables=stock.fact('menu_symbol_tables')['code']
    stored=stock.word(tables[str(catalog[2])]['address']+qrows[0]['key']*16)
    slots=rows(stock,stock.native_node(stock.symbol('ui_qfn_slot_picker_node')))
    assert len(slots)==camera.catalog.grid['rows']*camera.catalog.grid['columns']==16
    slot=slots[7];assignment=stock.native_node(slot['child'])
    qkeys=[r['key'] for r in rows(stock,assignment)
           if stock.word(tables[str(assignment[2])]['address']+r['key']*16)==stored]
    assert len(qkeys)==1
    facecode,=[code for code,name in stock.setting_names.items() if name=='UI_SETP_FACEDETECT']
    faceparent=stock.graph.roots[0x31]
    faces=[r for r in rows(stock,stock.native_node(faceparent))
           if r['child'] and stock.native_node(r['child'])[2]==facecode]
    assert len(faces)==1
    result=dict(firmware=firmware,stock=stock,proof=proof,setting=setting,live=live,
        primary=primary,quality=quality,picker=nodes[symbols[0]],fn_picker=nodes[symbols[1]],
        q_picker=nodes[symbols[2]],fn_selector=_assignment_selector(camera,stock,selector),fn_key=fnkeys[0],
        fn_contact=camera.catalog.data['inputs']['bindings']['fn'],
        q_selector=_assignment_selector(camera,stock,slot['child']),q_key=qkeys[0],q_tile=slot['key'],
        face=ref(menu=stock.native_node(faceparent)[0],key=faces[0]['key']))
    if proof is not None and choice_count(camera)==5:
        raw = import_module('decomp.mods.lib.exposure.exr2.added-photometry.raw-input.raw_input_target')
        result['raw']=raw.verify(stock)
        assert result['raw']['input_state']==proof['scalar']['input_state']
        assert result['raw']['fields']['photometry']['offset']==proof['scalar']['offset']
    camera._highlight_photometry_contract=result
    return result


def photometry_value(camera):
    return camera.word(_contract(camera)['live'])


def _field(camera,name):
    proof = _contract(camera).get('raw')
    if proof is not None:
        return camera.word(proof['input_state'] + proof['fields'][name]['offset'])
    return input_setting(camera, name)


def _underlay(camera):
    codec=_contract(camera)['raw']['native_photometry']
    byte=bytes(camera.board.read_memory(codec['bank']+codec['offset'],1,0))[0]
    return (byte>>codec['shift']) & ((1<<codec['bits'])-1)


def _saved(camera,guide,value,underlay=None):
    """Actual global preference: native byte or enrolled RAW named owner."""
    from pathlib import Path
    from decomp.tools import mod
    checked=_contract(camera);codec=checked['raw']['native_photometry']
    if codec['bits']==8:
        # Preserve the original X70 global-byte oracle, not a replacement flag.
        assert checked['firmware']=='x70-110'
        assert camera.board.read_memory(0xc9bef0+0x108,1,0)==bytes([value])
        return
    if 'raw_owner_metadata' not in checked:
        data=(Path(camera.inventory.build)/'mods.elf').read_bytes()
        elf=mod.read_elf(data)
        declarations=mod.check_stock_choice_persistence(data,linked=elf)
        from io import BytesIO
        from elftools.elf.elffile import ELFFile
        # Declaration records are INFO metadata; read_elf exposes loaded sections.
        metadata=ELFFile(BytesIO(data)).get_section_by_name('.x70mod.stock_choices').data()
        pairs=list(struct.iter_unpack('<2I',metadata))
        assert len(pairs)==len(declarations)
        found=[pointer for (pointer,size),row in zip(pairs,declarations)
            if row==dict(setting=checked['setting'],first_key=4,
                        settings_key='photometry',values=['raw_highlight'],maps_values=False)]
        assert len(found)==1,found
        registry=elf['symbols']['x70_stock_choices']
        assert registry['size'] and registry['size']%4==0
        checked['raw_owner_metadata']=(found[0],registry['size'])
    owner,registry_size=checked['raw_owner_metadata']
    enrolled=struct.unpack('<'+str(registry_size//4)+'I',
        camera.board.read_memory(camera.symbols['x70_stock_choices'],registry_size,0))
    assert enrolled.count(owner)==1,'RAW named owner is not actually enrolled once'

    registration=camera.word('FM_RawPhotometry_registration')
    assert registration==0
    selected=camera.word('FM_RawPhotometry_selected')
    native=_underlay(camera)
    assert selected==int(value==4),(selected,value)
    if value==4:
        assert underlay is not None and native==underlay,(underlay,native)
    else:
        assert native==value,(native,value)
    guide.report.setdefault('raw_named_preference',[]).append(dict(logical=value,
        owner=owner,selected=selected,registration=registration,native_underlay=native,
        expected_underlay=underlay,setting=checked['setting']))

def select_quality(camera, guide, value):
    camera.return_to_shooting()
    open_value(camera, _contract(camera)['quality'])
    with guide.step(f'Choose IMAGE QUALITY > {QUALITY_LABELS[value]}'):
        select_value(camera, value)
    camera.press('menu')
    camera.return_to_shooting()
    assert _field(camera,'ccd_raw') == (
        1 if value == 4 else 2 if value in (2,3) else 0)


def picker(camera):
    return camera.inventory.native_settings[camera.symbols['highlight_picker']]


def selected_photometry(camera):
    return camera.word(picker(camera)['value_address'])


def choice_count(camera):
    return picker(camera)['capacity']


def choose(camera, guide, value):
    camera.return_to_shooting()
    checked = _contract(camera)
    verify_saved = 'raw' in checked
    underlay = _underlay(camera) if verify_saved and value == 4 else None
    choice = checked['primary']
    with guide.step(t'Choose {choice.path()}'):
        row = select_reference(camera, choice)
    open_value(camera, choice, row=row)
    assert camera.menu()['pointer'] == picker(camera)['node']
    assert [row['value'] for row in camera.menu()['raw_items']] == list(range(choice_count(camera)))
    observations=[]
    def selected(menu):
        nonlocal underlay
        key=menu['selected_item']['value']
        if verify_saved and value == 4:
            native=_underlay(camera)
            if menu.get('owner') == 'focalized-ui' or key == 4:
                # Focalized UI commits on OK. Stock previews each ordinary
                # setting immediately. RAW must preserve the last saved value.
                assert native == underlay, (underlay, native, observations)
            else:
                assert native == key, (key, native)
                underlay = native
            if not observations or observations[-1]['key']!=key:
                observations.append(dict(key=key,native_underlay=native))
        return key==value
    with guide.step(f'Choose {LABELS[value]}'):
        camera.until('down', selected, 5)
        assert camera.menu()['selected_item']['value'] == value
    if observations:
        guide.report.setdefault('photometry_native_preview',[]).append(observations)
    camera.press('menu')
    camera.return_to_shooting()
    assert photometry_value(camera) == value
    if verify_saved:
        _saved(camera,guide,value,underlay)
    return underlay


def shooting(camera, guide, value):
    camera.return_to_shooting()
    camera.set_display_level('standard')
    with guide.step(f'View {LABELS[value]} in shooting'):
        assert photometry_value(camera) == value
        if value == 4:
            assert _field(camera,'drange') == 1
            assert _field(camera,'iso') >= 6
            def report():
                # Published metering-record ABI: six words and eight floats.
                return struct.unpack('<3I3i8f', camera.board.read_memory(
                    camera.symbols['highlight_meter_observation'], 56, 0))
            camera.wait_until(lambda: camera.word(camera.symbols['highlight_primary_trace']+20) == 0x200
                and report()[:3] == (1, 1, 1) and report()[7:9] == (360.0, 33.0),
                'native RAW HIGHLIGHT metering report')
            observed=report()
            assert observed[3] <= observed[4], observed
            assert observed[5] == observed[3]-observed[4], observed
            guide.report.setdefault('raw_highlight_reports', []).append(dict(
                peak_cev=observed[6], result_cev=observed[3], clip_offset_cev=360, margin_cev=33))
        def shooting_plane():
            # REC mode can settle before the LCD switches back to its
            # shooting engine and that engine publishes its main plane.
            instance = camera.osd_memory.lcd_instance()
            if instance is not None:
                return camera.board.scanout_main(instance, pixels=True, diagnostics=False)
            return None

        main = camera.wait_until(shooting_plane, 'native shooting main plane', track_frames=False)
        assert camera.session.sample(False)['ui']['mode'] == 3
        assert main is not None and main.rgb is not None
        assert float(main.rgb.std()) > 5, 'The native shooting scene is blank'


def _focal_q_page(camera, page):
    ui = camera.focalized_ui_menu
    return (ui.native_q(camera.board) and ui.q_page(camera.board) == page
            and camera.focalized_ui_display.owns_display(camera.board)
            and not ui.presentation_pending(camera.board))


def _wait_for_q_grid(camera):
    focal_q = 'x70_menu_style_focalized_only' in camera.symbols

    def ready():
        if focal_q:
            if not _focal_q_page(camera, 0):  # Q's live tiles
                return False
        elif not camera.menu_active():
            return False
        menu = camera.menu()
        return (menu['menu_id'] == camera.catalog.grid['menu_code']
                and 0 <= menu['cursor'] < camera.catalog.grid['rows'] * camera.catalog.grid['columns']
                and menu['selected_item'] is not None)
    try:
        camera.wait_until(ready, 'Focalized Q grid' if focal_q else 'native Q grid')
    except TimeoutError as error:
        state = camera.session.sample(False)
        menu = camera.menu()
        ui = state['ui']
        raise TimeoutError(
            f'{error}; final UI mode={ui["mode"]}, pending={ui["pending"]}, '
            f'busy={ui["busy"]}, menu={menu}') from error


@walkthrough('Turn off Face Detection for Photometry', role='test', feature='highlight_metering')
def ready(camera, guide):
    face = _contract(camera)['face']
    with guide.step('Choose FACE DETECTION'):
        row = select_reference(camera, face)
    open_value(camera, face, row=row)
    with guide.step('Choose OFF'):
        select_value(camera, 1)
        assert camera.menu()['selected_item']['value'] == 1
    camera.press('menu')
    camera.return_to_shooting()
    if choice_count(camera) == 5:
        select_quality(camera,guide,2)


def _open_fn_picker(camera, checked):
    """Validate the physical Fn shortcut against the stock PHOTOMETRY view."""
    pointer = checked['fn_picker']
    if not new_style(camera):
        camera.open_function_picker(pointer)
        assert camera.menu()['pointer'] == pointer
        return

    from emulator.viewer.stock_menu import descriptor
    from tools.focalized_ui.fn_picker import picker as focal_picker, stock_view

    # Focalized UI's FUNCTION popup has an action and option keys, but no
    # stock node pointer. Match the presented choices to the assigned view.
    ui = camera.focalized_ui_menu
    camera.press('fn')

    def shown():
        menu = camera.menu()
        if not menu or menu.get('selected_item') is None or not menu.get('raw_items'):
            return False
        # Some bodies keep stock's Fn view even when Focalized UI draws
        # the shooting menu. Check the view the physical press opened.
        if not ui.open(camera.board):
            return camera.menu_active() and menu['pointer'] == pointer
        return (ui.laid_out(camera.board) and not ui.presentation_pending(camera.board)
                and focal_picker(menu))

    camera.wait_until(shown, 'Fn PHOTOMETRY picker and choices')

    def native_view(node):
        view = descriptor(camera.board.read_memory, node, camera.catalog.menu_layout,
                          root_count=camera.catalog.data['menus']['root_count'])
        return dict(view, keys=[row['value'] for row in view['raw_items']])

    if ui.open(camera.board):
        view = stock_view(camera.menu(), pointer, transport=None, stock=native_view, fn_setting=None)
    else:
        assert camera.menu()['pointer'] == pointer
        view = native_view(pointer)
    assert view['setting_id'] == checked['setting']


@walkthrough('Assign Photometry to Fn', start_from=ready, feature='highlight_metering')
def assign_fn(camera, guide):
    checked = _contract(camera)
    guide.report['native_fn_contact'] = checked['fn_contact']
    button = ref(menu='ui_qfn_fn_buttons_node', key=camera.function_button_selector)
    photometry_function = ref(menu='ui_qfn_fn_assignment_node', key=checked['fn_key'], via=button)
    ui = hold_function_assignment(camera, guide)
    with guide.step(t'Choose {photometry_function}'):
        select_value(camera, checked['fn_key'])
    confirm_function_assignment(camera, ui)
    camera.return_to_shooting()
    if ui is not None:
        from emulator.testbed.guest_calls import guest_call
        assignment = camera.symbols['ui_qfn_fn_assignment_node']
        setting = camera.word(assignment + camera.catalog.menu_layout.fields['setting_id'])
        assert guest_call(camera.board, camera.symbols['FM_StockSettingsExr2_fnCurrent'],
                          setting, camera.function_button_selector) == checked['fn_key']

    _open_fn_picker(camera, checked)
    camera.press('back',navigation=True)
    camera.return_to_shooting()

@walkthrough('Every Photometry Fn choice', start_from=assign_fn, feature='highlight_metering')
def fn_choices(camera, guide):
    choose(camera, guide, 1)
    checked = _contract(camera)
    for value in range(choice_count(camera)):
        underlay = _underlay(camera) if 'raw' in checked and value == 4 else None
        _open_fn_picker(camera, checked)
        with guide.step(f'Choose {LABELS[value]}'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == value, 5)
            assert camera.menu()['selected_item']['value'] == value
        camera.press('menu')
        camera.return_to_shooting()
        if 'raw' in checked:
            _saved(camera,guide,value,underlay)
        shooting(camera, guide, value)


@walkthrough('Assign Photometry to Q', start_from=ready, feature='highlight_metering')
def assign_q(camera, guide):
    focal_q = 'x70_menu_style_focalized_only' in camera.symbols
    checked = _contract(camera)
    camera.return_to_shooting()
    with guide.step('Press and hold Q'):
        camera.hold_until('q', lambda menu: menu['pointer'] == camera.address('edit_quick_menu'))
    with guide.step('Choose the tile you want to change'):
        camera.select_q_tile(2, 4)
        assignment = camera.menu()
        assert assignment['selected_item']['value'] == checked['q_tile']
    focalized = assignment.get('owner') == 'focalized-ui'
    if focalized:
        camera.press('ok', navigation=True)
        camera.wait_until(lambda: camera.menu()['identity'] == ('q-choices', checked['q_tile']),
                          'Focalized Q assignment choices')
    else:
        assert assignment['selected_item']['child_pointer'] == checked['q_selector']
        camera.press('menu')
        assert camera.menu()['pointer'] == checked['q_selector']
    with guide.step(t'Choose {PHOTOMETRY}'):
        select_value(camera, checked['q_key'])
        assert camera.menu()['selected_item']['value'] == checked['q_key']
    camera.press('menu')
    if focal_q:
        camera.wait_until(lambda: _focal_q_page(camera, Q_PAGE_ASSIGNMENT), 'Focalized Q assignments')
        camera.press('back', navigation=True, capture=False)
        _wait_for_q_grid(camera)
        camera.select_q_tile(2, 4)
        camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                          and camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
                          and camera.shooting_display(),
                          'BACK closes Focalized Q to live view', seconds=4, track_frames=False)
    camera.return_to_shooting()
    camera.press('q', navigation=True, capture=False)
    _wait_for_q_grid(camera)
    if not focal_q:
        camera.select_q_tile(2, 4)
    with guide.step('Photometry in Q'):
        if focal_q:
            assert camera.focalized_ui_menu.q_focus(camera.board) == checked['q_tile']
            assert gl_shown(camera, title=True) == ['PHOTOMETRY']
        else:
            assert camera.menu()['selected_item']['child_pointer'] == checked['q_picker']
    camera.half_press_shutter()


def q_photometry(camera):
    """Read the focused tile from its active Q implementation."""
    ui = camera.focalized_ui_menu
    if ui.native_q(camera.board):
        # Focalized Q applies each turn directly. Stock has no staged preview.
        assert ui.q_focus(camera.board) == _contract(camera)['q_tile']
        return selected_photometry(camera)
    return camera.q_preview('highlight_picker')


def turn_q_photometry(camera, guide):
    """Wait for the applied choice on Focal Q and the staged choice on stock Q."""
    if camera.focalized_ui_menu.native_q(camera.board):
        before = selected_photometry(camera)
        with guide.action(), camera._input():
            camera.turn_control('command_control', 1,
                                lambda: selected_photometry(camera) != before)
    else:
        camera.dial(1)


def _q_dial_steps(camera, guide, values):
    """From the first of `values`, each turn of Q's dial selects the next in
    the main menu's order, then wraps to the first."""
    checked = _contract(camera)
    for value in values[1:] + values[:1]:
        underlay = _underlay(camera) if 'raw' in checked and value == 4 else None
        camera.press('q', navigation=True, capture=False)
        _wait_for_q_grid(camera)
        camera.select_q_tile(2, 4)
        if camera.focalized_ui_menu.native_q(camera.board):
            # Focalized Q's tiles are its own, as assign_q checks them.
            assert camera.focalized_ui_menu.q_focus(camera.board) == checked['q_tile']
            assert gl_shown(camera, title=True) == ['PHOTOMETRY']
        else:
            assert camera.menu()['selected_item']['child_pointer'] == checked['q_picker']
        with guide.step(f'Turn the rear dial to {LABELS[value]}'):
            turn_q_photometry(camera, guide)
            assert selected_photometry(camera) == value, (
                f'Q stepped to {LABELS[selected_photometry(camera)]}, not {LABELS[value]}')
            if camera.focalized_ui_menu.native_q(camera.board):
                # Focalized UI draws Q; stock's Q values are not staged.
                assert gl_shown(camera, title=True) == ['PHOTOMETRY']
            else:
                assert camera.q_preview('highlight_picker') == value
        camera.half_press_shutter()
        if 'raw' in checked:
            _saved(camera, guide, value, underlay)
        shooting(camera, guide, value)


@walkthrough('Every Photometry Q choice', start_from=assign_q, feature='highlight_metering')
def q_choices(camera, guide):
    if choice_count(camera) == 5:
        select_quality(camera, guide, 2)
    choose(camera, guide, 0)
    _q_dial_steps(camera, guide, list(range(choice_count(camera))))


@walkthrough('Every Photometry Q choice with a JPEG quality', start_from=assign_q,
             feature='highlight_metering')
def q_choices_jpeg(camera, guide):
    choose(camera, guide, 0)
    select_quality(camera, guide, 0)
    _q_dial_steps(camera, guide, [0, 1, 2, 3])


# The same dial in stock's own Q, where MENU STYLE is STOCK.
for_stock_style(q_choices)
for_stock_style(q_choices_jpeg)


@walkthrough('The photometry modes', start_from=ready, role='hero',
             feature='highlight_metering', hero=PHOTOMETRY)
def preview(camera, guide):
    """Apply every native photometry choice through the Focalized menu."""
    for value in range(choice_count(camera)):
        choose(camera, guide, value)
        camera.verify_option(
            'highlight_picker', value,
            lambda camera, guide, value=value: shooting(camera, guide, value))


def _prepare_raw_highlight_quality(camera, guide):
    if choice_count(camera) != 5:
        raise AssertionError('This guide requires RAW HIGHLIGHT')
    assign_fn(camera,guide)
    choose(camera, guide, 3)
    choose(camera,guide,4)


@walkthrough('Prepare RAW HIGHLIGHT quality coverage', role='test', feature='highlight_metering')
def raw_highlight_setup(camera, guide):
    ready(camera, guide)
    assign_q(camera, guide)
    _prepare_raw_highlight_quality(camera, guide)


def saved_photometry(camera):
    """The PHOTOMETRY preference stock saved; the metering in use can be HIGHLIGHT without changing it."""
    from emulator.testbed.guest_calls import guest_call
    setting=stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_PHOTOMETRYMODE']
    return guest_call(camera.board,camera.symbols['ui_setting_get_current_profile_value_forward'],setting)


def _verify_raw_highlight_quality(camera, guide, quality, underlay):
    raw=quality in (2,3,4)
    # Preserve the logical RAW preference and its actual native underlay even
    # when JPEG quality makes the effective input HIGHLIGHT.
    _saved(camera,guide,4,underlay)
    assert saved_photometry(camera) == 4
    select_quality(camera, guide, quality)
    effective=4 if raw else 3
    assert photometry_value(camera)==effective
    open_value(camera, _contract(camera)['primary'])
    with guide.step(f'PHOTOMETRY shooting: {QUALITY_LABELS[quality]}'):
        menu=camera.menu()
        assert menu['pointer']==_contract(camera)['picker']
        visible=[row['value'] for row,status in zip(menu['raw_items'],menu['item_statuses']) if status!=3]
        assert visible==list(range(5 if raw else 4)),visible
    camera.press('back',navigation=True)
    camera.return_to_shooting()


def _show_raw_highlight_quality_effect(camera, guide, quality, underlay):
    raw=quality in (2,3,4)
    effective=4 if raw else 3
    camera.set_display_level('standard')
    camera.press('q', navigation=True, capture=False)
    _wait_for_q_grid(camera)
    camera.select_q_tile(2,4)
    with guide.step(f'PHOTOMETRY Q: {LABELS[effective]} with {QUALITY_LABELS[quality]}'):
        assert q_photometry(camera) == effective
    camera.half_press_shutter()
    shooting(camera,guide,effective)
    expected_flag=0x200 if raw else 0x100
    def report():
        return struct.unpack('<3I3i8f',camera.board.read_memory(
            camera.symbols['highlight_meter_observation'],56,0))
    camera.wait_until(lambda:camera.word(camera.symbols['highlight_primary_trace']+20)==expected_flag
        and report()[:2]==(1,1) and ((report()[7:9]==(360.0,33.0))==raw),
        'completed RAW HIGHLIGHT / HIGHLIGHT metering report')
    observed=report()
    assert observed[5]==observed[3]-observed[4]
    if not raw:assert observed[13]>=observed[12]  # GR brightness honors its floor.
    _saved(camera,guide,4,underlay)
    assert saved_photometry(camera) == 4
    guide.report.setdefault('raw_highlight_quality_states',[]).append(dict(
        quality=QUALITY_LABELS[quality],saved=4,effective=effective,metering_flag=expected_flag,
        result_cev=observed[3],stock_cev=observed[4],detail=list(observed[6:])))


def _quality_guide(name, quality):
    title = 'RAW HIGHLIGHT and IMAGE QUALITY: ' + QUALITY_LABELS[quality]

    @walkthrough(title, start_from=raw_highlight_setup, feature='highlight_metering')
    def run(camera, guide):
        if choice_count(camera) != 5:
            raise AssertionError('This guide requires RAW HIGHLIGHT')
        underlay=choose(camera, guide, 4)
        camera.verify_option('highlight_picker', 4,
            lambda camera, guide: _verify_raw_highlight_quality(camera, guide, quality, underlay))
        _show_raw_highlight_quality_effect(camera, guide, quality, underlay)

    run.__name__ = name
    return run


raw_highlight_quality = _quality_guide('raw_highlight_quality', 4)
raw_highlight_quality_02 = _quality_guide('raw_highlight_quality_02', 3)
raw_highlight_quality_03 = _quality_guide('raw_highlight_quality_03', 0)
raw_highlight_quality_04 = _quality_guide('raw_highlight_quality_04', 1)
raw_highlight_quality_05 = _quality_guide('raw_highlight_quality_05', 6)
raw_highlight_quality_06 = _quality_guide('raw_highlight_quality_06', 2)


@walkthrough('RAW HIGHLIGHT after a JPEG-only Q change', start_from=raw_highlight_setup,
             feature='highlight_metering')
def raw_highlight_quality_07(camera, guide):
    if choice_count(camera) != 5:
        raise AssertionError('This guide requires RAW HIGHLIGHT')
    choose(camera, guide, 4)
    # An explicit JPEG-only Q change replaces the saved choice and skips the
    # unavailable RAW HIGHLIGHT key. RAW returning must keep that new choice.
    select_quality(camera,guide,0)
    camera.press('q',navigation=True)
    _wait_for_q_grid(camera)
    camera.select_q_tile(2,4)
    for _ in range(4):
        turn_q_photometry(camera, guide)
        assert photometry_value(camera)!=4
    with guide.step('PHOTOMETRY Q: HIGHLIGHT with FINE'):
        assert q_photometry(camera) == 3
    camera.half_press_shutter()
    select_quality(camera,guide,2)
    with guide.step('HIGHLIGHT with FINE+RAW'):
        assert photometry_value(camera)==3
        _saved(camera,guide,3)
        assert saved_photometry(camera) == 3
