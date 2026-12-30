"""Each button row's key binding choices (see _key_redirect)."""
from decomp.mods.controls.walkthroughs._key_redirect import key_guides
from ._catalog import CONTROLS, fixture
from .controls import choose as choose_value


def choose(camera, guide, row, value, label):
    camera.return_to_shooting()
    choose_value(camera, guide, 'bindings_row_' + row, value, label)


globals().update(key_guides(CONTROLS, choose, fixture('stock'), __name__))
