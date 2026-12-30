"""The names a build gives EDIT ASPECT RATIOS and its computed rows.

A preset's row is a command and a custom ratio's is a page of ENABLED, EDIT RATIO and DELETE. EXR II bodies link one
record that serves both; the others link one for each.
"""
RATIO_EDITOR = 'aspect_ratio_editor_item'
ADD_RATIO = 'aspect_ratio_editor__aspect_ratio_add_item'
CUSTOM_RATIO_PAGE = 'aspect_ratio_editor__rows__page_item'
CUSTOM_RATIO_ENABLED = 'aspect_ratio_editor__rows__page_row0_item'


def ratio_page(place):
    """The record that opens the page of the custom ratio at `place` in the catalog."""
    return f'aspect_ratio_editor__rows__row{place}_page_item'


def ratio_row(camera, place, *, custom=False):
    """The record of the ratio at `place` in the catalog."""
    command = f'aspect_ratio_editor__rows__row{place}_item'
    return command if not custom and command in camera.symbols else ratio_page(place)
