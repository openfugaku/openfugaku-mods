"""X-S10 3.11: without the memory a Focal page needs, MENU/OK and Q open stock's own menus.

The Focal pages live in one block of stock's graphics memory that lib/memory/xp4/graphics reserves once per start. No start
is known where stock refused it. Without the block `FM_pool_state` is 0 (it did not fit: asked anew at each press) or 3
(its self-test failed: never asked again), and the menu's tables are not taken. The guide puts a running camera into
state 3 from the emulator's side, since nothing a user does leads there. Before the page asked first, MENU/OK then
wrote the page's tables through a null pointer and the camera stopped with a data abort.

With the block refused MENU/OK opens stock's menu and Q stock's quick menu, both on the LCD and closed by DISP/BACK.
The guide then writes the state back to 2, and the next MENU/OK is the Focal page: the page looks at each press."""
import struct
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

handoff = import_module('decomp.mods.focalized-ui.xs10.walkthroughs._handoff')
stock = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.stock_handoff')

TAKEN, REFUSED = 2, 3                       # lib/memory/xp4/graphics FM_pool_state
SETTLED = 1.5                               # seconds: stock has drawn its screen


def _put(camera, name, value):
    camera.board.write_memory(nav.local_symbol(camera, name), struct.pack('<I', value))


def _opens_stock(camera, guide, control, title):
    """`control` opens a screen of stock's, which DISP/BACK closes; no Focal page and no error of its runtime."""
    shooting = handoff.picture(camera)
    with guide.step(title):
        camera.press(control, until=False, description=title)
        handoff.run(camera, SETTLED)
    opened = handoff.picture(camera)
    assert not nav.page_open(camera), camera.state()
    assert not stock._same_picture(opened, shooting), f'{title}: the LCD still shows the shooting screen'
    menu = camera.menu_open()
    camera.press('back', until=False, description='DISP/BACK')
    handoff.run(camera, SETTLED)
    assert not camera.menu_open() and stock._same_picture(handoff.picture(camera), shooting), camera.state()
    assert camera.focal_health().error == 0, camera.focal_health()
    return menu


@walkthrough("MENU/OK and Q open stock's menus when the Focal pages' memory was refused", role='test')
def stock_menus(camera, guide):
    assert nav.local_int(camera, 'FM_pool_state') == TAKEN
    tables = nav.local_int(camera, 'xt3_tables_block') & 0xffffffff
    with guide.fixture("lib/memory/xp4/graphics's reservation as a start leaves it whose request stock refused: "
                       'FM_pool_state 3, and the menu tables not taken from it'):
        _put(camera, 'FM_pool_state', REFUSED)
        _put(camera, 'xt3_tables_block', 0)
    assert _opens_stock(camera, guide, 'menu_ok', "MENU/OK with the memory refused: stock's menu"), "stock's menu"
    _opens_stock(camera, guide, 'quick', "Q with the memory refused: stock's quick menu")
    with guide.fixture('The reservation is there again'):
        _put(camera, 'FM_pool_state', TAKEN)
        _put(camera, 'xt3_tables_block', tables)
    nav.open_page(camera)
    with guide.step('MENU/OK with the memory there: the Focal page'):
        pass
    nav.close_page(camera)
    assert camera.focal_health().error == 0
