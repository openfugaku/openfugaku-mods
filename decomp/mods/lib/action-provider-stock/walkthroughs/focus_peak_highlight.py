"""FOCUS PEAK HIGHLIGHT, the camera's own peaking, chosen in the menu.

Stock keeps it in two settings: MF ASSIST, which says that peaking runs, and
the peaking strength and color. A menu that writes only the second shows the
choice and changes nothing in live view. The emulator does not draw the stock
peaking overlay, so the guide checks the image processor's peaking selector."""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs import stock_settings
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.menu_style import stock_offered, switch

MF_ASSIST = ref(menu='ui_shooting_menu_node', key=0x82)
HIGHLIGHT = ref(menu=0x1f, key=2, via=MF_ASSIST)
STANDARD = ref(menu=0x1f, key=0, via=MF_ASSIST)
STANDARD_TYPE, PEAKING_TYPE = 0, 2
CHOICES = [(color, strength) for color in ('WHITE', 'RED', 'BLUE') for strength in ('LOW', 'HIGH')]
# FFF19540 bits 16..29, measured on the X70.
SELECTOR_WORD = 0x540
SELECTOR = {'OFF': 0x3fff, 'LOW': 0x3c00, 'HIGH': 0x3e80}


def _live(camera):
    """MF ASSIST, peaking strength and color, and what live view was told."""
    bank, = json.loads(camera.board.native.device_states('exr2-isp-parameters'))
    return (*(stock_settings.value(camera, name) for name in
              ('mf_assist_type', 'mf_assist_peaking', 'mf_assist_peaking_color')),
            bank['words'][SELECTOR_WORD // 4] >> 16 & 0x3fff)


def _choose(camera, guide, title, row, expected):
    with guide.step(title):
        camera.open_menu_item(row)
    camera.return_to_shooting()
    camera.wait_until(lambda: _live(camera) == expected,
                      f'{title}: live view follows, {expected}')


@needs_built('lib-action-provider-stock/exr2')
@walkthrough('Choose every FOCUS PEAK HIGHLIGHT, then STANDARD', role='test')
def menu(camera, guide):
    with guide.step('Select manual focus'):
        camera.set_focus_mode('mf')
    for key, (color, strength) in enumerate(CHOICES):
        _choose(camera, guide, f'Choose {color} ({strength})', ref(menu=0x1f, key=key, via=HIGHLIGHT),
                (PEAKING_TYPE, 1 + key % 2, key // 2, SELECTOR[strength]))
    with guide.step('Choose STANDARD'):
        camera.open_menu_item(STANDARD)
    camera.return_to_shooting()
    camera.wait_until(lambda: _live(camera)[0] == STANDARD_TYPE and _live(camera)[3] == SELECTOR['OFF'],
                      'STANDARD ends peaking in live view')


def _settles(camera, expected, what):
    camera.return_to_shooting()
    camera.advance(1_000_000)
    assert _live(camera) == expected, (what, _live(camera), expected)


def _back_out(camera, guide):
    """BACK from the MF ASSIST page keeps nothing. Once FOCUS PEAK HIGHLIGHT's
    own page has opened, peaking stays on with the color and level it had
    (HIGH where none was chosen yet)."""
    camera.set_focus_mode('mf')
    before = _live(camera)
    assert before[0] == STANDARD_TYPE and before[3] == SELECTOR['OFF'], before
    with guide.step('Move to FOCUS PEAK HIGHLIGHT and press BACK'):
        camera.open_menu_item(MF_ASSIST)
        for _ in range(PEAKING_TYPE):
            camera.press('down', navigation=True)
        assert camera.menu()['selected_item']['value'] == PEAKING_TYPE
        moved = _live(camera)
        camera.press('back', navigation=True)
    _settles(camera, before, 'BACK from MF ASSIST keeps STANDARD')
    with guide.step('Open FOCUS PEAK HIGHLIGHT, move and press BACK'):
        camera.open_menu_item(HIGHLIGHT)
        camera.press('down', navigation=True)
        camera.press('back', navigation=True)
    level = before[1] or 2
    _settles(camera, (PEAKING_TYPE, level, before[2], SELECTOR[('LOW', 'HIGH')[level - 1]]),
             'BACK from FOCUS PEAK HIGHLIGHT keeps peaking')
    return before, moved


@needs_built('lib-action-provider-stock/exr2')
@walkthrough('Leave MF ASSIST and FOCUS PEAK HIGHLIGHT with BACK', role='test')
def back(camera, guide):
    before, moved = _back_out(camera, guide)
    assert moved == before, 'moving the cursor changes nothing'


@needs_built('lib-action-provider-stock/exr2')
@stock_offered
@walkthrough('Leave MF ASSIST and FOCUS PEAK HIGHLIGHT with BACK in MENU STYLE STOCK', role='test')
def stock_back(camera, guide):
    switch(camera, guide, 0)
    camera.return_to_shooting()
    _back_out(camera, guide)
