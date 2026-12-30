"""Stock scene numbers by name: a body's UILIB scene table shifts with the scenes its firmware has."""
from functools import cache


@cache
def _table(firmware_id):
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import names
    return names(Corpus(firmware_id))


def scene_ids(camera, *roles):
    """The body's numbers for UILIB_SUB_SCR_<role> scenes, in the order given."""
    table = _table(camera.catalog.firmware_id)
    return tuple(table['UILIB_SUB_SCR_' + role] for role in roles)
