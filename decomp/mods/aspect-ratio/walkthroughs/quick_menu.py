from tools.walkthroughs.framing.quick import _assign_tile,_dial_to,_assert_shooting,_assert_shooting_screenshot
"""Assign and operate Aspect Ratio through native menus and Q input."""
from tools.walkthroughs.framing.memory import main_image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.framing.outcomes import ASPECTS, SURROUNDS, apply_menu_choice, assert_aspect, assert_recording, expected_frame, _graphics

aspect = ref(menu='shape_aspect_item')
WIDE, NATIVE, XPAN = (next(i for i, item in enumerate(ASPECTS) if item.label == label)
                      for label in ('16:9', '3:2', '65:24'))


@walkthrough('Add Aspect Ratio through SET-UP')
def assign_aspect_ratio(camera, guide):
    if 'xpp_menu_q_owned' in camera.symbols and hasattr(camera, 'menu_entry'):
        from tools.walkthroughs.target import stock_setting_opener

        with guide.step('Open EDIT/SAVE QUICK MENU'):
            camera.open_menu_item(stock_setting_opener('UI_SETP_Q_MENU', firmware=camera.catalog.firmware_id))
        return _assign_quick_xt20(camera, guide)
    from tools.walkthroughs.target import stock_menus, stock_setting_ids, stock_setting_opener
    # The X70 keeps EDIT/SAVE QUICK MENU in BUTTON/DIAL SETTING; the X100T
    # keeps it in SET-UP itself.
    firmware = camera.catalog.firmware_id
    opener = stock_setting_opener('UI_SETP_Q_MENU', firmware=firmware)
    setting = stock_setting_ids(firmware)['UI_SETP_Q_MENU']
    editor, = [pointer for pointer, node in stock_menus(firmware).nodes.items() if node['setting'] == setting]
    with guide.step(t'Choose {opener.path()}'):
        camera.open_menu_item(opener)
        assert camera.menu()['pointer'] == editor
    guide.pause(1.5)

    _assign_tile(camera, guide)




@walkthrough('Edit the quick menu with the Q shortcut')
def assign_with_q(camera, guide):
    if 'xpp_menu_q_owned' in camera.symbols and hasattr(camera, 'menu_entry'):
        open_native_q_editor(camera, guide)
        return _assign_quick_xt20(camera, guide)
    with guide.step('Press and hold Q'):
        assert not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
    camera.hold_until('q', lambda m: m['pointer'] == camera.address('edit_quick_menu'))
    guide.pause(1.5)
    _assign_tile(camera, guide)


def open_native_q_editor(camera, guide):
    from tools.walkthroughs.target import stock_setting_ids

    setting = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_Q_MENU']
    with guide.step('Press and hold Q'):
        camera.return_to_shooting()
        with guide.action():
            camera.set_input('quick_menu_button', 'pressed', edge=True)
            try:
                camera.wait_until(lambda: camera.menu()['setting_id'] == setting,
                                  'the native Q assignment grid', seconds=5)
            finally:
                camera.set_input('quick_menu_button', 'released', edge=False)


def _assign_quick_xt20(camera, guide):
    from tools.walkthroughs.target import stock_setting_ids

    property_id = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_Q_MENU_SELECT1']
    entry = camera.menu_entry('shape_aspect_item')
    ownership = camera.symbols['xpp_menu_q_owned'] + 4 * entry
    tile = 7  # The second row, fourth column used by the shared guide.
    original_custom_slot = camera.word(ownership) & 1
    with guide.step('Assign ASPECT RATIO to the fourth tile in the second row'):
        camera.select_q_tile(2, 4)
        assert camera.menu()['cursor'] == tile
        camera.press('menu')
        assert camera.menu()['setting_id'] == property_id
        camera.select_native_menu_label('ASPECT RATIO')
        key = camera.menu()['selected_item']['value']
        camera.press('menu')
        assert camera.word('xpp_menu_assign_last') == ((property_id + tile) << 16 | key)
        assert camera.word(ownership) & (1 << tile)
        assert camera.word(ownership) & 1 == original_custom_slot
    camera.return_to_shooting()
    with guide.step('Open Q with ASPECT RATIO assigned'):
        camera.open_quick_menu()
        camera.select_q_tile(2, 4)
        assert camera.word(ownership) & (1 << tile)
    camera.close_quick_menu()


@walkthrough('Set shooting view to information off', role='test', feature='aspect_ratio')
def info_off_ready(camera, guide):
    camera.set_display_level('info_off')
    with guide.step('Information off'):
        assert camera.display_level() == 'info_off'


@walkthrough('Add and use Aspect Ratio in the quick menu', start_from=info_off_ready)
def aspect_ratio(camera, guide):
    if 'xpp_menu_q_owned' in camera.symbols and hasattr(camera, 'open_quick_menu'):
        return _use_quick_xt20(camera, guide)
    custom_tile = camera.q_assignment(0)
    assign_with_q(camera, guide)
    with guide.step(t'Choose {aspect}',
                    'Press Q. Turn the rear command dial to preview the available ratios.'):
        camera.press('q', navigation=True)
        assert camera.menu()['menu_id'] == camera.catalog.grid['menu_code']  # Q menu: X70 0xad, X100T 0xa0
        camera.select_q_tile(2, 4)
        assert camera.q_assignment(7) == 'shape_aspect_item'
        assert camera.q_assignment(0) == custom_tile

    for index, ratio in enumerate(ASPECTS):
        if index:
            camera.press('q', navigation=True)
            camera.select_q_tile(2, 4)
        with guide.step(f'{ratio.label} in Q', hold=1.5):
            _dial_to(camera, 'shape_aspect_item', index)
            assert camera.q_preview('shape_aspect_item') == index
        with guide.step('Press Q to apply and return to shooting'):
            camera.press('q')
        with guide.step(f'View the {ratio.label} framing', hold=2):
            _assert_shooting(camera, index, surround=0)
        _assert_shooting_screenshot(camera, index)
        from tools.walkthroughs.framing.preview import assert_preview
        assert_preview(camera, index, shooting=True)


def _use_quick_xt20(camera, guide):
    # The stock IMAGE SIZE aspect byte written by input_set_aspect (0xbf3d2c)
    # distinguishes the three native frames from the added crops on 3:2.
    carrier = ASPECTS[NATIVE].code
    presets = ((NATIVE, 1), (WIDE, 2), (8, 3), (5, 1), (6, 1), (XPAN, 1), (2, 1))

    def aspect_state():
        aspect = camera.board.read_memory(0x1158da1, 1, 0)[0]
        return aspect, camera.word('shape_aspect_ratio')

    assign_with_q(camera, guide)
    assert aspect_state() == (1, carrier), aspect_state()
    camera.open_quick_menu()
    camera.select_q_tile(2, 4)
    for index, (ratio, native) in enumerate((*presets[1:], presets[0])):
        label = ASPECTS[ratio].label
        expected = (native, ASPECTS[ratio].code if native == 1 else carrier)
        with guide.step(f'Choose {label} in Q', still=index == 0):
            camera.turn_dial('front_command_dial', 1)
            observed = camera.wait_until(lambda: aspect_state() == expected,
                                         f'{label} to apply in Q', seconds=4)
            assert observed and aspect_state() == expected
    with guide.step('Keep the aspect ratio and return to shooting'):
        camera.close_quick_menu()
        assert aspect_state() == (1, carrier)
        assert camera.mode() == camera.catalog.modes['record']










def _choose_theme(camera, guide, index, label):
    from tools.walkthroughs.menu_style import choose
    choose(camera, guide, index)
    camera.return_to_shooting()


def _glass(camera, guide, theme, label):
    _choose_theme(camera, guide, theme, label)
    assign_with_q(camera, guide)
    camera.set_display_level('info_off')
    camera.press('q', navigation=True)
    camera.select_q_tile(2, 4)
    screenshots = {}
    for index in (NATIVE, WIDE, XPAN):
        with guide.step(f'{ASPECTS[index].label} behind {label} Q glass', hold=2):
            _dial_to(camera, 'shape_aspect_item', index)
            assert camera.menu()['menu_id'] == camera.catalog.grid['menu_code']  # Q menu: X70 0xad, X100T 0xa0
            assert camera.q_preview('shape_aspect_item') == index
            # Staging must leave the applied ratio at the initial 3:2.
            assert_aspect(camera, NATIVE)
        screenshots[index] = guide.report['steps'][-1]['screenshot']
        import numpy as np
        graphics = _graphics(camera)
        partials = []
        for plane in graphics:
            x, y, width, height = expected_frame(index, 100, plane.shape[1])
            alpha = plane[y:y+height, x:x+width, 3]
            partials.append(float(((alpha > 0) & (alpha < 255)).mean()))
        partial = max(partials)
        assert partial > .5, ('Q glass is not translucent', label, partial)
        guide.report.setdefault('q_glass_frames', []).append(dict(
            theme=label, aspect=ASPECTS[index].label, screenshot=screenshots[index],
            partial_alpha_fraction=partial,
            main=dict(main_image(camera).state)))
    # Unmasked 3:2 against staged 16:9: the bands the 16:9 mask covers.
    _compare_q_bands(camera, screenshots[NATIVE], screenshots[WIDE])
    for band in ('top_glass', 'bottom_glass'):
        difference = guide.report['q_glass_comparison']['differences'][band]
        assert difference['changed_pixel_fraction'] > .9, ('No staged crop behind Q glass', label, band, difference)
    with guide.step('Half-press the shutter to apply and return to shooting'):
        camera.half_press_shutter()
    with guide.step('View the 65:24 framing', hold=2):
        _assert_shooting(camera, XPAN)
    _assert_shooting_screenshot(camera, XPAN)


def _compare_q_bands(camera, baseline, staged):
    """Measure actual LCD composites where a staged 16:9 mask would appear."""
    import numpy as np
    from PIL import Image
    before, after = (np.asarray(Image.open(camera.output/name).convert('RGB')).astype(int)
                     for name in (baseline, staged))
    assert before.shape == after.shape == (480, 720, 3)
    _, top, _, height = expected_frame(WIDE, 100, 720)
    regions = dict(top=(0, 0, 720, top), bottom=(0, top+height, 720, 480),
                   top_glass=(360, 8, 430, 30), bottom_glass=(170, 448, 240, 472))
    differences = {}
    for name, (left, upper, right, lower) in regions.items():
        difference = np.abs(after[upper:lower, left:right]-before[upper:lower, left:right])
        differences[name] = dict(bounds=[left, upper, right, lower],
            mean_absolute_rgb_difference=float(difference.mean()),
            max_absolute_rgb_difference=int(difference.max()),
            changed_pixel_fraction=float((difference.max(axis=2) > 0).mean()))
    camera.guide.report['q_glass_comparison'] = dict(
        baseline=baseline, staged=staged, differences=differences)


@needs(ref(menu='menu_style_item'), 'X100VI')
@walkthrough('Choose a wide frame through X100VI Q glass')
def x100vi_glass(camera, guide):
    _glass(camera, guide, 1, 'X100VI')


@needs(ref(menu='menu_style_item'), 'CUPERTINO')
@walkthrough('Choose a wide frame through CUPERTINO Q glass')
def cupertino_glass(camera, guide):
    _glass(camera, guide, 2, 'CUPERTINO')
