"""Independent feature guides branching from the shared shooting-menu starter."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import (ASPECTS, SURROUNDS, DESQUEEZES, FACTORS, apply_menu_choice,
                       assert_recording, manual_focus, photograph)
from tools.walkthroughs.framing.size import choose_size



def _setting(camera, guide, item, text):
    with guide.step(t'Choose {item}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(t'{item}', text):
        assert camera.menu()['setting_id'] == camera.setting_id(camera.inventory.items[camera.symbols[item.menu]])


@walkthrough('Aspect Ratio')
def aspect_ratio(camera, guide):
    _setting(camera, guide, ref(menu='shape_aspect_item'),
             'Choose a landscape, square, panoramic, or portrait frame.')








# These branches keep their original standalone picker introductions above,
# then continue through every applied result. The menu starter remains shared.
