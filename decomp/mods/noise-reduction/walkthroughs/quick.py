"""NOISE REDUCTION on the Q tile: every value displayed and applied through Q."""
from fujimod.walkthroughs import walkthrough
from ._engine import LEVELS, nr_field, ROWS, assert_mod_level

KEYS = tuple(key for key, _, _ in ROWS)


def nr_tile(camera):
    node = camera.word('noise_reduction_quick')
    return next((row['index'] for row in camera.menu()['raw_items'] if row['child_pointer'] == node), None)


def assign_quick(camera, guide):
    with guide.step('Press and hold Q'):
        camera.hold_until('q', lambda menu: menu['pointer'] == camera.address('edit_quick_menu'))
    with guide.step('Choose row 2, column 4'):
        camera.select_q_tile(2, 4)
    camera.press('menu', navigation=True)
    with guide.step('Assign NOISE REDUCTION'):
        camera.until('up', lambda menu: menu['selected_item']['setting_id'] == 0x175, 60)
    camera.press('menu')
    camera.return_to_shooting()


@walkthrough('Show and apply every NOISE REDUCTION value on the Q tile')
def quick_values(camera, guide):
    camera.set_focus_mode('mf')
    camera.return_to_shooting()
    camera.press('q', navigation=True)
    if nr_tile(camera) is None:
        camera.press('q')
        camera.return_to_shooting()
        assign_quick(camera, guide)
        camera.press('q', navigation=True)
    camera.press('q')
    camera.return_to_shooting()
    for index, (key, _, label) in enumerate(ROWS):
        camera.press('q', navigation=True)
        tile = nr_tile(camera)
        camera.select_q_tile(tile // 4 + 1, tile % 4 + 1)
        for _ in range(len(KEYS) + 1):
            current = KEYS.index(camera.word('noise_reduction_value')) \
                if camera.word('noise_reduction_enabled') else \
                KEYS.index(camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)))
            if current == index:
                break
            camera.dial(1 if current < index else -1)
        else:
            raise AssertionError(f'Q could not select {label}')
        with guide.step(f'NOISE REDUCTION Q: {label}'):
            assert camera.menu()['selected_item']['child_pointer'] == camera.word('noise_reduction_quick')
        camera.half_press_shutter()
        camera.return_to_shooting()
        with guide.step(f'Apply {label}'):
            if key in LEVELS:
                assert_mod_level(camera, key, label)
            else:
                assert camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == key, label
                assert camera.word(camera.symbols['noise_reduction_enabled']) == 0, label
