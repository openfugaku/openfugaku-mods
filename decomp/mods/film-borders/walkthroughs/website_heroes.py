"""All five border styles, with a representative native frame result."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.photos import latest_saved_photo
from . import shooting_menu as menu


@walkthrough('Choose every film border style', start_from=menu.borders_reference,
             role='hero', hero=ref(menu='borders_style_item'))
def borders_style(camera, guide):
    # The focused style guides photograph every option; this hero keeps one
    # actual frame result while it demonstrates the complete style list.
    reference = menu._planes(camera, latest_saved_photo(camera, strict=True))
    menu._styles(camera, guide, (1, 2, 4, 3, 0), reference, photo_styles=(4,))
