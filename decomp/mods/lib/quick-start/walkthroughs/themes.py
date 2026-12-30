"""The QUICK START row in SET-UP > POWER MANAGEMENT under every menu theme.

The row follows AUTO POWER OFF and HIGH PERFORMANCE in the stock-drawn list
(lib/menu-power, the same binding shape as SCREEN SET-UP's lib/menu-screen).
Each guide selects it and opens its choices with one theme active.
"""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.applicability import needs

ITEM = 'quick_start_item'
TWENTY_THREE = 2


def _guide(style):
    settings = json.dumps({'menu': {'style': style, 'quick_start': 23}}).encode()

    @needs(ref(menu=ITEM))
    @card_files({'FUJIMOD/SETTINGS.JSN': settings})
    @walkthrough(f'QUICK START row in POWER MANAGEMENT with the {style} theme')
    def row(camera, guide):
        seconds = camera.symbols['x70_quick_start_seconds']
        camera.wait_until(lambda: camera.word(seconds) == 1428, 'QUICK START loaded', seconds=15)
        target = ref(menu=ITEM)
        with guide.step(t'Select {target.path()}'):
            camera.select_menu_item(target)
            assert camera.menu_is_open()
        camera.open_menu_item(target)
        with guide.step('QUICK START choices, 23 MIN selected'):
            assert camera.menu()['selected_item']['value'] == TWENTY_THREE
        camera.press('menu')
    row.walkthrough_factory = True
    return row


stock = _guide('stock')
x100vi = _guide('x100vi')
cupertino = _guide('cupertino')
teenage = _guide('teenage')
eva01 = _guide('eva01')
