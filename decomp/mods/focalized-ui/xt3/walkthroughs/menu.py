"""X-T3 5.11: SET UP > FUJIMOD SET-UP in the STOCK look holds MENU STYLE alone, and its picker offers STOCK and
X100VI.
SET UP > USER SETTING > DATE/TIME opens Focal's own editor and sets the clock.
Q > FLASH FUNCTION SETTING: the modes the tile lists, none dimmed; M is kept (emulator.viewer.xt3_511.focal_quick_flash)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_date_time
from emulator.viewer.xt3_511 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_quick_flash
from tools.walkthroughs import menu_activity

from .x100vi_menu import STOCK, STYLES

SET_UP = 5


def _fujimod_set_up(camera):
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'FUJIMOD SET-UP')


@walkthrough('Choose MENU STYLE on the X-T3', role='test')
def menu_style(camera, guide):
    _fujimod_set_up(camera)
    style = lambda: nav.local_int(camera, 'xt3_style')
    assert nav.window(camera) == [('MENU STYLE', 'STOCK')] and style() == STOCK, (nav.window(camera), style())
    opened = nav.open_picker(camera, 'MENU STYLE')
    assert opened.choices == len(STYLES), opened.choices
    labels = []
    for index in range(len(STYLES)):
        nav.move_choice(camera, index)
        labels.append(nav.choice_label(camera))
    assert tuple(labels) == STYLES, labels
    nav.move_choice(camera, STOCK)
    with guide.step('Choose MENU STYLE > STOCK'):
        camera.press('menu_ok', until=lambda: not nav.state(camera).picker, description='MENU STYLE STOCK')
    assert nav.window(camera) == [('MENU STYLE', 'STOCK')] and style() == STOCK
    assert camera.focal_health().error == 0
    nav.leave_group(camera)
    nav.close_page(camera)


@walkthrough('Open DATE/TIME and change the clock on the X-T3', role='test')
def date_time(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'USER SETTING')
    focal_date_time.walk(camera, guide, nav)
    nav.leave_group(camera)
    nav.close_page(camera)


@walkthrough('List the flash modes the Q screen offers on the X-T3 and keep M', role='test')
def q_flash(camera, guide):
    # With no flash unit stock's row state keeps two modes, M and flash off (popup keys 3 and 6), neither dimmed;
    # FLASH FUNCTION SETTING (0x60b) applies at the X-T3's getter bound, setp_property_limit 0x60f. The walk starts
    # on M and keeps it. Flash off (row 2) is not applied: stock writes it only through its Q screen's rear command
    # dial, which the X-T3 emulator does not model, so the stock settings-store reference
    # (firmware/xt3/5.11/settings-watch-reference.json) holds no write of it and the store watch would refuse it.
    listed = focal_quick_flash.walk(camera, guide, skip=(1,))
    assert listed == (2, 0), listed
    assert camera.focal_health().error == 0


@walkthrough('Menu keys and touches postpone AUTO POWER OFF on the X-T3; the open menu does not', role='test')
def activity(camera, guide):
    row = lambda: nav.state(camera).row

    def press(key):
        before = row()
        camera.press(key.lower(), until=lambda: row() != before, description=f'{key} to move the focus')

    menu_activity.check(camera, guide, restarts=('ui_activity_reset', 'ui_display_off_policy'),
                        open_menu=lambda: nav.open_page(camera), press=press,
                        clock_hz=100 * camera.board.touch_period())
    nav.close_page(camera)
