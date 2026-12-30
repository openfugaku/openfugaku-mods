"""Independent feature guides branching from the shared shooting-menu starter."""
from fujimod.walkthroughs import open_menu, ref, walkthrough
from tools.walkthroughs.fixtures import ordinary_still_inputs
from tools.walkthroughs.framing.outcomes import (ASPECTS, DESQUEEZES, apply_menu_choice, image_size,
                       manual_focus, photograph)
from tools.walkthroughs.framing.size import choose_size


shape = ref(menu='shape_item')
shape_menu = open_menu(shape, title='Shape & Aspect shooting menu')


@ordinary_still_inputs
@walkthrough('Prepare the 2X JPEG option checks', start_from=shape_menu)
def jpeg_ready(camera, guide):
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    choose_size(camera, guide, 2)
    assert image_size(camera) == 2
    # At 2X the JPEG gate has a visible, measurable effect for both choices.
    apply_menu_choice(camera, guide, 'shape_desqueeze_item', 6, DESQUEEZES[6])


def jpeg_option(index, label, prerequisite):
    @walkthrough('Desqueeze JPEG '+label, start_from=prerequisite)
    def choose(camera, guide):
        apply_menu_choice(camera, guide, 'shape_jpeg_item', index, label)
        def verify(camera, guide):
            camera.return_to_shooting()
            with guide.step('Information off'):
                camera.set_display_level('info_off')
            # ea_pixel lives at ui_input_settings+0x58 on the X70 and +0x54 on
            # the X100T; read the body's located field instead of an offset.
            size = image_size(camera)
            width, height = ASPECTS[4].dimensions[size]
            expected = (width if index else width*2, height)
            photograph(camera, guide, 4, factor=200, dimensions=expected)
        camera.verify_option('shape_jpeg_item', index, verify)
    choose.walkthrough_factory = True
    return choose


jpeg_off = jpeg_option(1, 'OFF', jpeg_ready)
desqueeze_jpeg = jpeg_option(0, 'ON', jpeg_off)
