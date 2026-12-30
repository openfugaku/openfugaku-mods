from tools.walkthroughs.framing.quick import _assign_tile,_dial_to,_assert_shooting,_assert_shooting_screenshot
from tools.walkthroughs.applicability import needs_built
from fujimod.walkthroughs import ref,walkthrough
from tools.walkthroughs.framing.outcomes import ASPECTS,SURROUNDS,apply_menu_choice,assert_aspect,assert_recording
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.framing.quick import _assign_tile,_dial_to,_assert_shooting,_assert_shooting_screenshot

# SHAPE & ASPECT's ASPECT RATIO comes from aspect-ratio.
@needs_built('aspect-ratio')
@walkthrough('Add and use every Surround View in the quick menu')
def surround_view(camera, guide):
    custom_tile = camera.q_assignment(0)
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, ASPECTS[1].label)
    camera.return_to_shooting()
    with guide.step('Press and hold Q'):
        assert camera.session.state['ui']['mode'] == 3
    camera.hold_until('q', lambda menu: menu['pointer'] == camera.address('edit_quick_menu'))
    guide.pause(1.5)
    _assign_tile(camera, guide, 'shape_surround_item', row=2, column=3)
    assert camera.q_assignment(0) == custom_tile
    for index, label in enumerate(SURROUNDS):
        camera.press('q', navigation=True)
        camera.select_q_tile(2, 3)
        with guide.step(f'{label} in Q'):
            _dial_to(camera, 'shape_surround_item', index)
            assert camera.q_preview('shape_surround_item') == index
        with guide.step('Press Q to apply and return to shooting'):
            camera.press('q')
        with guide.step(f'View {label} around the 65:24 frame'):
            _assert_shooting(camera, 1, surround=index)
        _assert_shooting_screenshot(camera, 1)
