"""X-E4 2.01: SET UP > FUJIMOD SET-UP in the Focal menu: MENU STYLE (STOCK alone) and HIDE FEATURES (every feature
SHOW and HIDE). Hiding FOCALIZED UI itself hands MENU back to the stock menu, which has no row to bring it back."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav

SET_UP = 'SET UP'
FOCALIZED_UI = 'FOCALIZED UI'


def _fujimod_set_up(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')


@walkthrough('Choose MENU STYLE on the X-E4', role='test')
def menu_style(camera, guide):
    _fujimod_set_up(camera)
    style = lambda: nav.local_int(camera, 'xt3_style')
    assert dict(nav.window(camera))['MENU STYLE'] == 'STOCK' and style() == 0, (nav.window(camera), style())
    # X100VI needs the X-T3's menu tree (xt3_tree_none.c Focalized_xt3StyleCount).
    opened = nav.open_picker(camera, 'MENU STYLE')
    assert opened.choices == 1 and nav.choice_label(camera) == 'STOCK', (opened.choices, nav.choice_label(camera))
    with guide.step('Choose MENU STYLE > STOCK'):
        camera.press('menu_ok', until=lambda: not nav.state(camera).picker, description='MENU STYLE STOCK')
    assert dict(nav.window(camera))['MENU STYLE'] == 'STOCK' and style() == 0
    assert camera.focal_health().error == 0
    nav.leave_group(camera)
    nav.close_page(camera)


@walkthrough('Hide and show every feature in HIDE FEATURES on the X-E4', role='test')
def hide_features(camera, guide):
    _fujimod_set_up(camera)
    nav.enter_group(camera, 'HIDE FEATURES')
    # The X-E4 image may register FOCALIZED UI as its only feature; the SHOW/HIDE round trip below then has no
    # other feature to walk, and the guide still hides FOCALIZED UI and checks MENU goes back to the stock menu.
    features = nav.row_labels(camera)
    assert FOCALIZED_UI in features, features
    count = lambda: nav.mod_int(camera, 'fm_features_hidden_count')
    shown = count()
    bits = nav.local_symbol(camera, 'bits')
    shown_bits = struct.unpack('<I', camera.read(bits, 4))[0]
    for feature in (f for f in features if f != FOCALIZED_UI):
        assert dict(nav.window(camera))[feature] == 'SHOW', (feature, nav.window(camera))
        nav.choose_label(camera, feature, 'HIDE')
        with guide.step(f'Choose HIDE FEATURES > {feature} > HIDE'):
            pass
        assert dict(nav.window(camera))[feature] == 'HIDE' and count() == shown + 1, (feature, count())
        nav.choose_label(camera, feature, 'SHOW')
        with guide.step(f'Choose HIDE FEATURES > {feature} > SHOW'):
            pass
        assert dict(nav.window(camera))[feature] == 'SHOW' and count() == shown, (feature, count())
    # FOCALIZED UI last: the page gives the stock menu back, which cannot show it again.
    nav.choose_label(camera, FOCALIZED_UI, 'HIDE')
    assert count() == shown + 1
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)
    camera.press('menu_ok', until=lambda: camera.menu_open() == 1, description='the stock menu')
    assert not nav.page_open(camera)
    with guide.step('Press MENU/OK to open the stock menu'):
        pass
    camera.press('back', until=lambda: camera.menu_open() == 0, description='the stock menu to close')
    # No stock row shows the feature again: put the settings bit back as loading SETTINGS.JSN does.
    with guide.fixture('Restore the FOCALIZED UI feature bit the stock menu cannot switch on'):
        camera.board.write_memory(bits, struct.pack('<I', shown_bits))
        camera.board.write_memory(camera.mod_address('fm_features_hidden_count'), struct.pack('<I', shown))
    nav.open_page(camera)
    nav.close_page(camera)
