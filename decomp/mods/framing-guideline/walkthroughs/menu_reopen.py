"""Choosing a stock guide through Focalized UI leaves the menu usable."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.framing.outcomes import GUIDELINES, apply_menu_choice


@needs_built('focalized-ui')
@walkthrough('A stock guide keeps the Focalized menu', role='test',
             feature='framing_guideline')
def grid_menu_reopen(camera, guide):
    # GRID 24 and GRID 9 are stock captions whose compact value is the glyph
    # the caption begins with. The value used to be drawn as a vector, and
    # one vector without a page ended the UI session.
    if 'Focalized_xt20Probe' in camera.symbols:
        return _grid_menu_reopen_xpp(camera, guide)
    camera.wait_until(lambda: camera.word('x70_menu_style_selected') == 5,
                      'FUJIMOD menu style', seconds=5)
    for index in (2, 1):
        label = GUIDELINES[index - 1]
        apply_menu_choice(camera, guide, 'shape_guideline_item', index, label)
        camera.return_to_shooting()
        with guide.step(f'{label} leaves MENU usable'):
            assert not camera.menu_active()
            camera.press('menu')
            camera.wait_until(camera.menu_active, 'MENU opens the menu again', seconds=5)
            assert camera.focalized_ui_menu.open(camera.board)
        camera.return_to_shooting()


def _grid_menu_reopen_xpp(camera, guide):
    from tools.walkthroughs.target import stock_setting_opener

    row = stock_setting_opener('UI_SETP_OSD_FRAME', firmware=camera.catalog.firmware_id)
    probe = camera.symbols['Focalized_xt20Probe']
    # Focalized_XT20Probe begins with registered, opens, closes, active, error.
    def active():
        return camera.word(probe + 12) == 1

    def open_focalized(context):
        opens = camera.word(probe + 4)
        camera.press('menu')
        try:
            camera.wait_until(lambda: active() and camera.word(probe + 4) > opens,
                              'the native Focalized menu', seconds=5)
        except TimeoutError:
            raise AssertionError(
                f'{context}: Focalized MENU did not open, openings {opens} -> '
                f'{camera.word(probe + 4)}, active {active()}, error {camera.word(probe + 16)}'
            ) from None
        assert camera.word(probe + 16) == 0, context

    camera.wait_until(lambda: camera.word(probe) == 1, 'native Focalized UI registration', seconds=5)
    with guide.step('Open Focalized MENU before changing the grid'):
        camera.return_to_shooting()
        open_focalized('Before changing the grid')
    camera.return_to_shooting()
    for label, key in (('GRID 24', 3), ('GRID 9', 0)):
        with guide.step(f'Choose {label}'):
            camera.open_menu_item(row)
            assert camera.select_menu_option_if_available(key), (label, key)
        camera.press('menu')
        camera.return_to_shooting()
        camera.open_menu_item(row)
        assert camera.menu()['selected_item']['value'] == key, label
        camera.return_to_shooting()
        with guide.step(f'{label} leaves MENU usable'):
            assert not camera.menu_active()
            camera.wait_until(lambda: not active(), 'Focalized menu closed', seconds=5)
            open_focalized(label)
        camera.return_to_shooting()
