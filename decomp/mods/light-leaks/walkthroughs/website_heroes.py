"""All light-leak levels in one card's recording."""
from fujimod.walkthroughs import ref, walkthrough
from . import shooting_menu as menu


@walkthrough('Choose every light leaks level', role='hero', hero=ref(menu='light_leaks_level_item'),
             start_from=menu.light_leaks_reference)
def light_leaks_level(camera, guide):
    menu._levels(camera, guide, (1, 0, 2), 'light_leaks_level', verify_off_photo=False,
                 resumed=True)
