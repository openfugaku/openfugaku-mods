"""X-T3 5.11: SET UP > FUJIMOD SET-UP draws SHUTTER COUNT with the number in the camera's own lifetime record, in
the X100VI look. The row takes no focus and has no option, so the guide reads the texts the page draws."""
from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.fixtures import card_files

from decomp.mods.focalized_ui.xt3.walkthroughs.x100vi_live_values import SETUP_TITLE, _rail_to
from decomp.mods.focalized_ui.xt3.walkthroughs.x100vi_menu import _press, _settled, _tree_up
from decomp.mods.focalized_ui.xt3.walkthroughs.x100vi_setup import FUJIMOD_SET_UP, _enter

ROW = 'SHUTTER COUNT'


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"x100vi"}}'})
@walkthrough('Read SHUTTER COUNT on the X-T3', role='test')
def shutter_count(camera, guide):
    camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
    _settled(camera, 'the X100VI menu')
    _rail_to(camera, SETUP_TITLE)
    _enter(camera, FUJIMOD_SET_UP)
    fired = camera.u32(int(camera.target['stock_shutter_count'], 16))
    with guide.step('View SHUTTER COUNT at the top of FUJIMOD SET-UP'):
        texts = drawn_texts(camera.board, camera.symbols)
        assert ROW in texts, texts
        assert texts[texts.index(ROW) + 1] == str(fired), (fired, texts)
    _press(camera, 'back', lambda: _tree_up(camera), 'SET UP')
    assert camera.focal_health().error == 0
