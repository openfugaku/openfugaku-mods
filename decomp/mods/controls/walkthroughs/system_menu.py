"""The grouped AE/AF & SCENE row, not the physical button assignment."""
from emulator.testbed.guest_calls import guest_call
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.menu_frames import gl_menu_style, gl_shown, no_stock_menu_frames
from tools.walkthroughs.heroes import observe_options
from tools.walkthroughs.applicability import needs

PAGE = ref(menu='ae_af_lock_item')
ROWS = (('ae_af_lock_mode_item', 0x57, 0x20),
        ('ae_af_lock_button_item', 0x54, 0xe0),
        ('scene_position_item', 0x34, 0x166))
SCENE_POSITION_PARTS = 15


def current(camera, setting):
    return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)


def select_choice(camera, keys, index):
    """Navigate to a stock choice by row position, not its firmware key."""
    selected = camera.menu()['selected_item']['value']
    current_index = keys.index(selected)
    key = keys[index]
    camera.until('up' if index < current_index else 'down',
                 lambda menu: menu['selected_item']['value'] == key, len(keys))
    assert camera.menu()['selected_item']['value'] == key


def _choice_keys(camera, stock_key):
    stock = camera._menu_references().stock
    shooting = stock.pointer('ui_shooting_menu_node')
    popup = stock.row(shooting, stock_key)['child']
    return [row['key'] for row in stock.nodes[popup]['rows']]


def scene_choice_partitions(keys):
    """Partition actual stock row indices into fifteen exhaustive groups."""
    return tuple(tuple(range(part, len(keys), SCENE_POSITION_PARTS))
                 for part in range(SCENE_POSITION_PARTS))


def exercise(camera, guide, name, stock_key, setting, indices=None):
    keys = _choice_keys(camera, stock_key)
    item = camera.inventory.items[camera.symbols[name]]
    reference = ref(menu=name)
    camera.open_menu_item(reference)
    menu = camera.menu()
    offered = [row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses'])
               if row['value'] != 0x7ffffffd and status < 2]
    assert offered == keys, (name, keys, offered)
    original = keys.index(menu['selected_item']['value'])
    camera.press('back')
    # Start away from the current value and finish by actually restoring it.
    selected_indices = tuple(range(len(keys))) if indices is None else tuple(indices)
    assert len(set(selected_indices)) == len(selected_indices)
    assert all(0 <= index < len(keys) for index in selected_indices)
    targets = [index for index in selected_indices if index != original]
    if indices is None:
        order = targets + [original]
    elif original in selected_indices:
        if targets:
            order = targets + [original]
        else:
            warm = next(index for index in range(len(keys)) if index != original)
            order = [warm, original]
    else:
        order = targets + [original]
    for index in order:
        camera.open_menu_item(reference)
        with guide.step(f'Choose {item["label_text"]}: option {index + 1}'):
            select_choice(camera, keys, index)
            observe_options(camera, guide, item['identity'])
            if gl_menu_style(camera):
                assert gl_shown(camera), 'The updated picker drew no text'
        camera.press('menu')

        def verify(camera, guide):
            try:
                camera.return_to_shooting()
            except Exception:
                base = camera.symbols['ui_input_settings']
                probe = camera.render_probe()
                guide.report['scene_position_return'] = {
                    'setting': setting,
                    'value': current(camera, setting),
                    'record_mode': camera.word(base),
                    'auto_lever': camera.word(base + 8),
                    'srauto': camera.word(base + 0xc),
                    'display_mode': camera.word(base + 0xf0),
                    'current_page': probe.get('current_page'),
                    'expected_pages': camera._shooting_pages(),
                    'cursor_active': camera.word(
                        camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']),
                }
                raise
            with guide.step(f'Apply {item["label_text"]}: option {index + 1} and read it back'):
                assert current(camera, setting) == keys[index]
                camera.open_menu_item(reference)
                assert camera.menu()['selected_item']['value'] == keys[index]
                assert current(camera, setting) == keys[index]
                if gl_menu_style(camera):
                    assert gl_shown(camera)
            camera.press('back')

        camera.verify_option(name, index, verify)


@needs(PAGE)
@walkthrough('Use the grouped AE/AF & SCENE settings', role='test', feature='menu_order')
def ae_af_scene(camera, guide):
    with no_stock_menu_frames(camera, 'AE/AF & SCENE'):
        with guide.step('Open AE/AF & SCENE'):
            camera.select_menu_item(PAGE)
        camera.open_menu_item(PAGE)
        with guide.step('AE/AF-LOCK MODE, AE/AF-LOCK BUTTON and SCENE POSITION'):
            menu = camera.menu()
            assert [row['value'] for row in menu['raw_items']] == [1, 2, 3]
            assert menu['item_statuses'][2] == 2, menu
            if gl_menu_style(camera):
                assert 'AE/AF & SCENE' in gl_shown(camera, title=True)
        for row in ROWS[:2]:
            exercise(camera, guide, *row)
        camera.return_to_shooting()


def _scene_position_guide(part):
    @needs(PAGE)
    @walkthrough(f'Use the SCENE POSITION choices in group {part + 1}',
                 role='test', feature='menu_order')
    def scene_position(camera, guide):
        with no_stock_menu_frames(camera, 'AE/AF & SCENE'):
            # No fixture changes the scene to avoid an unsupported native path.
            # ADVANCED SR AUTO remains a real failure if the board cannot run it.
            with guide.step('Move the AUTO lever to AUTO'):
                camera.set_control_position('auto_mode_selector_lever', 'AUTO',
                    lambda: camera.word(camera.symbols['ui_input_settings']) not in (0x21, 0x22, 0x23, 0x24))
            keys = _choice_keys(camera, ROWS[2][1])
            indices = scene_choice_partitions(keys)[part]
            assert 1 <= len(indices) <= 2, (part, len(keys), indices)
            exercise(camera, guide, *ROWS[2], indices=indices)
            camera.return_to_shooting()
            with guide.step('Return the AUTO lever to manual'):
                camera.set_control_position('auto_mode_selector_lever', 'manual',
                    lambda: camera.word(camera.symbols['ui_input_settings']) in (0x21, 0x22, 0x23, 0x24))

    scene_position.__name__ = f'scene_position_{part + 1}'
    scene_position.walkthrough_factory = True
    return scene_position


for _part in range(SCENE_POSITION_PARTS):
    globals()[f'scene_position_{_part + 1}'] = _scene_position_guide(_part)
