"""Independent feature guides branching from the shared shooting-menu starter."""
from fujimod.walkthroughs import open_menu, ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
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




def _desqueeze_option(camera, guide, index):
    camera.return_to_shooting()
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    choose_size(camera, guide, 0)
    if index == 0:
        apply_menu_choice(camera, guide, 'shape_desqueeze_item', 1, DESQUEEZES[1])
    for index in (index,):
        apply_menu_choice(camera, guide, 'shape_desqueeze_item', index, DESQUEEZES[index])
        def verify(camera, guide):
            camera.return_to_shooting()
            with guide.step('Information off'):
                camera.set_display_level('info_off')
            from tools.bringup.input_settings_layout import fields
            # IMAGE SIZE (ea_pixel): X70 +0x58, X100T +0x54.
            size = camera.word(camera.symbols['ui_input_settings'] + fields(camera.catalog.firmware_id)['ea_pixel'][0])
            width, height = ASPECTS[4].dimensions[size]
            # The saved JPEG only expands when DESQUEEZE JPEG is built
            # (lib/shaped-capture); DESQUEEZE alone corrects the display.
            # Explicit independent expansion oracle; JPEG widths align upward.
            if 'shape_jpeg_item' in camera.symbols:
                expected = (((width * FACTORS[index] + 1599) // 1600) * 16, height)
            else:
                expected = (width, height)
            photograph(camera, guide, 4, factor=FACTORS[index], dimensions=expected)
        camera.verify_option('shape_desqueeze_item', index, verify)


def _option(index):
    @still_capture_inputs
    @walkthrough(f'Desqueeze {DESQUEEZES[index]}', start_from=shape_menu)
    def selected(camera, guide):
        _desqueeze_option(camera, guide, index)
    selected.walkthrough_factory = True
    return selected


for _index in range(len(DESQUEEZES)):
    globals()[f'desqueeze_{_index}'] = _option(_index)
