"""All modified native IMAGE SIZE Menu/Fn/Q views preserve the selected crop."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, image_size, manual_focus, photograph
from tools.walkthroughs.framing.size import SIZES, SIZE_KEYS, choose_size, linked_size_keys, xt20_image_size
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.target import stock_setting_row

size_item = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_PIXEL')

def _sizes(camera, guide, size):
    manual_focus(camera, guide)
    if 'FM_XppImageSize_rows' in camera.symbols:
        return _native_sizes(camera, guide, size)
    apply_menu_choice(camera, guide, 'shape_aspect_item', 5, ASPECTS[5].label)
    camera.return_to_shooting()
    for size in (size,):
        choose_size(camera, guide, size)
        camera.return_to_shooting()
        camera.verify_option('shape_image_size_menu', size,
            lambda camera, guide: photograph(camera, guide, 5, dimensions=ASPECTS[5].dimensions[size]))


def _native_sizes(camera, guide, size):
    with guide.step('Choose ASPECT RATIO 4:3'):
        camera.open_menu_item('shape_aspect_item')
        camera.select_native_menu_label('4:3')
    camera.press('menu')
    camera.return_to_shooting()
    assert camera.word('shape_aspect_ratio') == ASPECTS[5].code
    choose_size(camera, guide, size)
    _native_size_photo(camera, guide, size)


def _native_size_photo(camera, guide, size):
    # X-T20 JPEG dimensions for a centered 4:3 crop, aligned to 16 pixels.
    expected = ((5328, 4000), (3776, 2832), (2672, 2000))[size]
    with guide.step(f'Take a 4:3 photograph at size {SIZES[size]}'):
        photo = camera.take_photo()
        assert photo['dimensions'] == expected, photo
    with guide.step('View the photograph'):
        playback = camera.enter_playback(photo)
        assert playback['path'] == photo['path'] and playback['dimensions'] == expected, playback


def _function_picker(camera):
    """The list an Fn button assigned to IMAGE SIZE opens: this mod's table where it links one, else stock's."""
    linked = 'shape_image_size_function'
    if linked in camera.symbols:
        return camera.word(linked)
    return camera.catalog.data['addresses']['ui_image_size_fn_picker_node']


def _function_size(camera, guide, size):
    manual_focus(camera, guide)
    camera.return_to_shooting()
    selector = camera.function_button_selector
    node = camera.function_assignment_node
    with guide.step(f'Press and hold Fn{selector+1}'):
        camera.hold_until('fn', lambda menu: menu['pointer'] == node)
    with guide.step(t'Choose {size_item}'):
        # Keep the existing native IMAGE SIZE assignment key. The physical
        # selector comes from the checked body catalog, never a fixed Fn6 row.
        menu = camera.menu()
        assert menu['pointer'] == node
        assert (menu['menu_id'], menu['setting_id']) == camera.menu_header(node), menu
        select_value(camera, 0x0a)
        assert camera.menu()['selected_item']['value'] == 0x0a
    camera.press('menu')
    camera.return_to_shooting()
    for size in (size,):
        picker = _function_picker(camera)
        camera.open_function_picker(picker)
        assert camera.menu()['pointer'] == picker
        if 'shape_image_size_function' in camera.symbols:
            item = camera.inventory.items[camera.symbols['shape_image_size_function']]
            assert camera.menu()['setting_id'] == camera.setting_id(item)
        with guide.step(f'Choose {SIZES[size]}'):
            key = (linked_size_keys(camera) or SIZE_KEYS)[size]
            current = camera.menu()['selected_item']['value']
            camera.until('up' if key < current else 'down',
                lambda menu: menu['selected_item']['value'] == key, 4)
        camera.press('menu')
        camera.return_to_shooting()
        photograph(camera, guide, 4, dimensions=ASPECTS[4].dimensions[size])


def _quick_size(camera, guide, size):
    manual_focus(camera, guide)
    if 'FM_XppImageSize_rows' in camera.symbols:
        return _native_quick_size(camera, guide, size)
    # Restored defaults do not assign IMAGE SIZE to a Q tile. Select its
    # stock assignment (key 5 -> profile 5 -> Q operation 0x3b) through Q's
    # editor before exercising the modified native display.
    with guide.step('Press and hold Q'):
        pass
    camera.hold_until('q', lambda menu: menu['pointer'] == camera.address('edit_quick_menu'))
    with guide.step('Choose the tile you want to change', 'Row 2, column 4.'):
        camera.select_q_tile(2, 4)
    camera.press('menu', navigation=True)
    with guide.step(t'Choose {size_item}'):
        camera.until('up', lambda menu: menu['selected_item']['value'] == 5, 50)
    camera.press('menu')
    camera.return_to_shooting()
    for size in (size,):
        camera.press('q', navigation=True)
        node = camera.word('shape_image_size_quick')
        # X70 Q tiles point at the picker node. X100T tiles are Q slots of
        # their own (RAM, 0x2c apart): use the tile assigned above, row 2,
        # column 4; the dial below proves it changes IMAGE SIZE.
        tile = next((row['index'] for row in camera.menu()['raw_items'] if row['child_pointer'] == node), None)
        linked = tile is not None
        tile = tile if linked else 7
        with guide.step('Choose the IMAGE SIZE tile'):
            camera.select_q_tile(tile//4+1, tile%4+1)
            assert not linked or camera.menu()['selected_item']['child_pointer'] == node
        for _ in range(4):
            current = image_size(camera)
            if current == size:
                break
            camera.dial(1 if current < size else -1)
        else:
            raise AssertionError(f'Native Q could not select {SIZES[size]}')
        with guide.step(f'IMAGE SIZE Q: {SIZES[size]}'):
            assert image_size(camera) == size
        camera.half_press_shutter()
        photograph(camera, guide, 4, dimensions=ASPECTS[4].dimensions[size])


def _native_quick_size(camera, guide, size):
    from tools.walkthroughs.target import stock_setting_ids
    from .quick_menu import open_native_q_editor

    # Keep an added crop across the native IMAGE SIZE change.
    apply_menu_choice(camera, guide, 'shape_aspect_item', 5, ASPECTS[5].label)
    open_native_q_editor(camera, guide)
    with guide.step('Assign IMAGE SIZE to the fourth tile in the second row'):
        camera.select_q_tile(2, 4)
        camera.press('menu')
        camera.select_native_menu_label('IMAGE SIZE')
        key = camera.menu()['selected_item']['value']
        camera.press('menu')
        property_id = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_Q_MENU_SELECT1'] + 7
        assert camera.word('xpp_menu_assign_last') == (property_id << 16 | key)
    camera.return_to_shooting()
    with guide.step(f'Choose IMAGE SIZE {SIZES[size]} in Q'):
        camera.open_quick_menu()
        camera.select_q_tile(2, 4)
        for _ in range(len(SIZES)):
            previous = xt20_image_size(camera)
            camera.turn_dial('front_command_dial', 1)
            camera.wait_until(lambda: xt20_image_size(camera) != previous, 'IMAGE SIZE to change in Q', seconds=3)
            if xt20_image_size(camera) == size:
                break
        assert xt20_image_size(camera) == size, ('Native Q IMAGE SIZE', SIZES[size], xt20_image_size(camera))
        assert camera.word('shape_aspect_ratio') == ASPECTS[5].code
        camera.close_quick_menu()
    _native_size_photo(camera, guide, size)


def _guide(surface, run, size):
    @still_capture_inputs
    @walkthrough(f'Use IMAGE SIZE {SIZES[size]} through {surface}')
    def selected(camera, guide):
        camera.prepare_still_capture()
        run(camera, guide, size)
    selected.walkthrough_factory = True
    return selected


for _surface, _run in (('menu', _sizes), ('fn', _function_size), ('q', _quick_size)):
    for _size in range(3):
        globals()[f'{_surface}_{SIZES[_size].lower()}'] = _guide(_surface, _run, _size)
