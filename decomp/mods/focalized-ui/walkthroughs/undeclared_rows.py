"""Stock screens Focalized UI hands over: MOUNT ADAPTOR SETTING's lens list
and SCREEN SET-UP's FRAMING GUIDELINE choices."""
from fujimod.walkthroughs import ref, walkthrough
from emulator.testbed.guest_calls import guest_call
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.menu_rows import menu_row
from tools.walkthroughs.target import firmware_id, stock_setting_ids, stock_setting_row

MOUNT_ADAPTOR = 'UI_SETP_MNT_ADPT'
LENSES = 6
GUIDELINES = 10
NONE = 0
GOLDEN_RATIO = 4
SCREEN_SET_UP = ref(menu='ui_setup_menu_node', key=0x79)
FRAMING_GUIDELINE = ref(menu='ui_screen_setup_node', key=12)


def _lens(camera):
    setting = stock_setting_ids(camera.board.firmware_id)[MOUNT_ADAPTOR]
    return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting) & 0xffffffff


def _choose_lens(camera, guide, lens):
    setting = stock_setting_ids(camera.board.firmware_id)[MOUNT_ADAPTOR]
    # Focalized UI lists the row past the shooting menu's mod rows, where
    # its stock key does not name it: it is reached by its label.
    camera.select_menu_item(stock_setting_row('ui_shooting_menu_node', 'UI_SETP_ISO',
                                              firmware=camera.board.firmware_id))
    for _ in range(80):
        if menu_row(camera, camera.menu()['cursor']).get('label') == 'MOUNT ADAPTOR SETTING':
            break
        camera.press('down', navigation=True)
    else:
        raise AssertionError('MOUNT ADAPTOR SETTING is not listed')
    camera.press('ok', navigation=True)
    camera.board.run(60_000_000)
    menu = camera.menu()
    with guide.step('MOUNT ADAPTOR SETTING shows stock\'s lens list'):
        assert menu['owner'] == 'stock' and menu['setting_id'] == setting, menu
        assert menu['selected_item']['value'] == _lens(camera), menu
    start = menu['selected_item']['value']
    for _ in range((lens - start) % LENSES):
        camera.press('down', navigation=True)
    assert camera.menu()['selected_item']['value'] == lens
    camera.press('back', navigation=True)
    camera.board.run(60_000_000)
    with guide.step(f'BACK sets LENS {lens + 1}'):
        assert _lens(camera) == lens
        menu = camera.menu()
        assert menu['owner'] == 'focalized-ui' and menu['setting_id'] != setting, menu


if MOUNT_ADAPTOR in stock_setting_ids(firmware_id()):
    @walkthrough('Choose a lens in MOUNT ADAPTOR SETTING', role='test', feature='mount_adaptor')
    def mount_adaptor(camera, guide):
        camera.board.run(60_000_000)
        original = _lens(camera)
        _choose_lens(camera, guide, (original + 1) % LENSES)
        _choose_lens(camera, guide, original)


def _choose_guideline(camera, guide, choice):
    """Choose it on stock's list; the choice that was set before."""
    from tools.walkthroughs.navigation import select_value
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: camera.menu()['owner'] == 'stock'
                      and camera.menu()['pointer'] == camera.symbols['shape_popup'],
                      "stock's FRAMING GUIDELINE choices", seconds=15, track_frames=False)
    camera.board.run(60_000_000)
    # The first entry is the list's title.
    assert [row['value'] for row in camera.menu()['raw_items'][1:]] == list(range(GUIDELINES)), camera.menu()
    before = camera.menu()['selected_item']['value']
    select_value(camera, choice)
    with guide.step(f'Choose FRAMING GUIDELINE {choice}'):
        assert camera.menu()['selected_item']['value'] == choice, camera.menu()
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: camera.focalized_ui_display.owns_display(camera.board)
                      and camera.focalized_ui_menu.open(camera.board)
                      and camera.menu()['selected_item']['value'] == FRAMING_GUIDELINE.key,
                      'SCREEN SET-UP on FRAMING GUIDELINE', seconds=15, track_frames=False)
    return before


@needs_linked('x70_menu_style_focalized_only', 'shape_popup', 'shape_guide')
@walkthrough('Choose FRAMING GUIDELINE in SCREEN SET-UP', role='test', feature='framing_guideline')
def framing_guideline(camera, guide):
    camera.open_menu_item(SCREEN_SET_UP)
    camera.select_menu_item(FRAMING_GUIDELINE)
    assert _choose_guideline(camera, guide, GOLDEN_RATIO) == NONE
    camera.wait_until(lambda: camera.word('shape_guide') == GOLDEN_RATIO,
                      'the stored GOLDEN RATIO guide', seconds=5, track_frames=False)
    # NONE hides the guideline and leaves shape_guide as it is, so stock's
    # list is what shows that each choice was kept.
    assert _choose_guideline(camera, guide, NONE) == GOLDEN_RATIO
    assert _choose_guideline(camera, guide, NONE) == NONE
