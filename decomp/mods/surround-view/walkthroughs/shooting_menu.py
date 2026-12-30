"""Independent feature guides branching from the shared shooting-menu starter."""
from tools.walkthroughs.applicability import needs_built
from fujimod.walkthroughs import open_menu, ref, walkthrough
from tools.walkthroughs.framing.outcomes import (ASPECTS, SURROUNDS, DESQUEEZES, FACTORS, apply_menu_choice,
                       assert_recording, manual_focus, photograph)
from tools.walkthroughs.framing.size import choose_size


shape = ref(menu='shape_item')
shape_menu = open_menu(shape, title='Shape & Aspect shooting menu')


def _setting(camera, guide, item, text):
    with guide.step(t'Choose {item.path(relative_to=shape)}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(t'{item}', text):
        assert camera.menu()['setting_id'] == camera.setting_id(camera.inventory.items[camera.symbols[item.menu]])




# SHAPE & ASPECT's ASPECT RATIO comes from aspect-ratio.
@needs_built('aspect-ratio')
@walkthrough('Surround View', start_from=shape_menu)
def surround_view(camera, guide):
    _setting(camera, guide, ref(menu='shape_surround_item'),
             'Choose how the area outside your frame is displayed.')
    with guide.step('The row shows the option pictogram in place of text'):
        # The declared row's TEXT names the pictogram as the node's value
        # resource; the record hands it to stock as the row's value.
        from emulator.testbed.guest_calls import guest_call
        pictograms = ('shape_surround_black_row', 'shape_surround_semi_transparent_row',
                      'shape_surround_line_row')
        resource = guest_call(camera.board, camera.symbols['x70_menu_item_value_resource'],
                              camera.symbols['shape_surround_item']) & 0xffffffff
        assert resource == camera.symbols[pictograms[camera.word('shape_surround_view')]], hex(resource)
    _surround_options(camera, guide)


def _surround_options(camera, guide):
    camera.return_to_shooting()
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, ASPECTS[1].label)
    for index in (1, 0, 2):
        apply_menu_choice(camera, guide, 'shape_surround_item', index, SURROUNDS[index])
        def verify(camera, guide):
            camera.return_to_shooting()
            with guide.step(f'View {SURROUNDS[index]} around the 65:24 frame'):
                assert camera.word('shape_surround_view') == index
            assert_recording(camera, 1, surround=index)
        camera.verify_option('shape_surround_item', index, verify)
