from tools.walkthroughs.applicability import needs_built
from fujimod.walkthroughs import ref,walkthrough
from tools.walkthroughs.framing.outcomes import ASPECTS,SURROUNDS,apply_menu_choice,assert_aspect,assert_recording,select_choice
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.framing.function import assign_function, open_function

# SHAPE & ASPECT's ASPECT RATIO comes from aspect-ratio.
@needs_built('aspect-ratio')
@walkthrough('Choose every Surround View with Fn')
def surround_view(camera, guide):
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, ASPECTS[1].label)
    apply_menu_choice(camera, guide, 'shape_surround_item', 0, SURROUNDS[0])
    camera.return_to_shooting()
    assign_function(camera, guide, 'shape_surround_item')
    camera.set_display_level('info_off')
    for index in (1, 2, 0):
        with guide.step('Press the Wi-Fi function button'):
            open_function(camera, 'shape_surround_item')
        with guide.step(f'Choose {SURROUNDS[index]}'):
            select_choice(camera, index)
        camera.press('menu')
        def verify(camera, guide):
            with guide.step(f'{SURROUNDS[index]} shooting view'):
                assert_recording(camera, 1, surround=index)
        camera.verify_option('shape_surround_item', index, verify)
        from tools.walkthroughs.framing.preview import assert_preview
        assert_preview(camera, 1, index, shooting=True)
