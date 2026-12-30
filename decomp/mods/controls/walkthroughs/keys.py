"""Each button row's key binding choices on the X70 (see _key_redirect)."""
from tools.walkthroughs.navigation import select_value
from decomp.mods.controls.walkthroughs._key_redirect import key_guides
from decomp.mods.controls.walkthroughs.native._catalog import CONTROLS, fixture
from ._menu import choose as choose_path, function_path, new_style


def choose(camera, guide, row, value, label):
    item = 'bindings_row_' + row
    camera.return_to_shooting()
    if new_style(camera):
        with guide.step(label):
            choose_path(camera, function_path(camera, item), value)
        return
    camera.open_menu_item(item)
    with guide.step(label):
        select_value(camera, value)
    camera.press('menu')


globals().update(key_guides(CONTROLS, choose, fixture('stock'), __name__))
