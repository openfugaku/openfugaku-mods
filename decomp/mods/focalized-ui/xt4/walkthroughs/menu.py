"""X-T4 2.12: SET UP > FUJIMOD SET-UP in the Focal menu: MENU STYLE (STOCK, FUJIMOD) and HIDE FEATURES (every feature
SHOW and HIDE; FOCALIZED UI is not one of them).
Every choice is a commit of its row's mod item with illustrated postconditions."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav
from emulator.viewer.xt4_212.stock_menu import StockMenu

SET_UP = 'SET UP'
FOCALIZED_UI = 'FOCALIZED UI'


def _fujimod_set_up(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')


@walkthrough('Choose MENU STYLE on the X-T4', role='test')
def menu_style(camera, guide):
    _fujimod_set_up(camera)
    style = lambda: nav.local_int(camera, 'xt3_style')
    original = dict(nav.window(camera))['MENU STYLE']
    assert original == 'STOCK' and style() == 0, (original, style())
    nav.choose_label(camera, 'MENU STYLE', 'FUJIMOD')
    with guide.step('Choose MENU STYLE > FUJIMOD'):
        pass
    assert dict(nav.window(camera))['MENU STYLE'] == 'FUJIMOD' and style() == 1
    nav.choose_label(camera, 'MENU STYLE', 'STOCK')
    with guide.step('Choose MENU STYLE > STOCK'):
        pass
    assert dict(nav.window(camera))['MENU STYLE'] == 'STOCK' and style() == 0
    assert camera.focal_health().error == 0
    nav.leave_group(camera)
    nav.close_page(camera)


def _commit(camera, guide, feature, choice, verify):
    """Apply `choice` on the HIDE FEATURES row `feature` and run `verify` as that commit's postconditions."""
    nav.open_picker(camera, feature)
    labels = nav.picker_choices(camera)
    assert labels == ['SHOW', 'HIDE'], (feature, labels)
    item = nav.picker_item(camera)
    assert item is not None, (feature, 'the picker is no HIDE FEATURES row of the mod')
    index = labels.index(choice)
    with guide.step(f'Choose HIDE FEATURES > {feature} > {choice}'):
        nav.apply_choice(camera, index)
    camera.verify_option(item, index, verify)


@walkthrough('Hide and show every feature in HIDE FEATURES on the X-T4', role='test')
def hide_features(camera, guide):
    _fujimod_set_up(camera)
    nav.enter_group(camera, 'HIDE FEATURES')
    features = nav.row_labels(camera)
    # FOCALIZED UI is no HIDE FEATURES row on X-Processor 4 bodies: the stock menu has no FujiMod row, so hiding
    # the page would lock it out (the X-T3 and X-S10 guides assert the same).
    assert FOCALIZED_UI not in features and features, features
    count = lambda: nav.mod_int(camera, 'fm_features_hidden_count')
    shown = count()

    def viewed(feature, choice, hidden):
        def verify(camera, guide):
            nav.wait_row_shows(camera, feature, choice)
            with guide.step(f'View HIDE FEATURES > {feature} > {choice}'):
                assert dict(nav.window(camera))[feature] == choice, (feature, nav.window(camera))
                assert count() == shown + hidden, (feature, count(), shown)
        return verify

    for feature in features:
        nav.goto_row(camera, feature)  # the list may be longer than the screen
        assert dict(nav.window(camera))[feature] == 'SHOW', (feature, nav.window(camera))
        _commit(camera, guide, feature, 'HIDE', viewed(feature, 'HIDE', 1))
        _commit(camera, guide, feature, 'SHOW', viewed(feature, 'SHOW', 0))
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


STOCK_ROW = 'REGULATORY'
USER_SETTING = 'USER SETTING'
REGULATORY_MODE = 14
# Stock's I.Q. table, the page its menu opens on.
IQ_TABLE = 0x01516fa0


@walkthrough('Hand SET UP > USER SETTING > REGULATORY to the stock menu on the X-T4', role='test')
def stock_handoff(camera, guide):
    """OK on a row Focal does not draw closes the page and walks stock's own menu to the row with injected keys, ending
    with stock's OK on it. Stock opens on I.Q.; each injected key must move it (its table or cursor changes) until it
    shows the row's screen, and Focal must not be drawing over it. The REGULATORY screen itself takes no key in the
    emulator, with or without Focal, so the walk is the proof that stock answers keys."""
    _fujimod_set_up(camera)
    nav.leave_group(camera)
    nav.enter_group(camera, USER_SETTING)
    nav.goto_row(camera, STOCK_ROW)
    stock = StockMenu(camera)
    injected = camera.injected_keys()
    # Stock's tables, in the order the walk shows them: the first is the I.Q. page stock opens on (the node reads 0
    # while Focal's page is up), and the walk is quicker than a wait, so a probe notes each table as it appears.
    seen = []

    def watch():
        node = stock.node()
        if node and (not seen or seen[-1] != node):
            seen.append(node)

    with camera.probing(watch):
        camera.press('menu_ok', until=lambda: camera.injected_keys() != injected, description='the hand-off to start')
        try:
            # Stock opens the screen about 120 s of camera time after the walk's last OK (2,400 ticks of the overlay's
            # 50 ms timer, 4.1 G instructions; the walk itself takes 2 G), so the limit covers both with room.
            camera.wait_until(lambda: camera.mode() == REGULATORY_MODE, 'stock to open the REGULATORY screen',
                              instruction_limit=9_000_000_000)
        except TimeoutError as stalled:
            raise TimeoutError(f'{stalled}; stock walked through {[hex(table) for table in seen]}') from stalled
    camera.wait_stock_still()
    with guide.step('Stock opened its menu on the I.Q. page and the injected keys moved it to other tables'):
        assert seen and seen[0] == IQ_TABLE, ('stock did not open on its I.Q. table', [hex(table) for table in seen])
        assert seen[-1] != IQ_TABLE, ('stock never left its I.Q. table', [hex(table) for table in seen])
    with guide.step('Stock shows the REGULATORY screen: the walk sent its keys and stopped'):
        assert not nav.page_open(camera), camera.state()
        assert camera.injected_keys() - injected >= 10, ('the walk stopped early', camera.injected_keys() - injected)
        assert camera.cursor_row() == 10, camera.state()
