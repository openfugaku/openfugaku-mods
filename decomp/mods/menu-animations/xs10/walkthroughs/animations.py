"""X-S10 3.11: SET UP > SCREEN SET-UP > MENU ANIMATIONS in the Focal menu, OFF and ON through the keypad.

menu-animations/xpp declares the row on lib/menu's SCREEN SET-UP list (xpp_menu_screen_node, the X-S10's
setup_show_table from target facts). The setting changes only Focal's motion policy (`FM_MenuAnimations_reduceMotion`,
which a Focal runtime root's `reduce_motion` asks), so X-Processor 4 requires focalized-ui for this mod (mod.json
`xp4.requires_mods`), and with focalized-ui on the card MENU/OK opens the Focal page, not the stock menu. This
guide walks that page.

On X-Processor 4 the row's `visible` (menu-animations/xpp/animations.c) asks for the root accessor `Focalized_root`
(focalized-ui/xt3_root.c), and that root's `reduce_motion` is `FM_MenuAnimations_reduceMotion`.

The X-S10's Focal navigation is the X-E4's: its camera class extends the X-E4's, whose key names already reach the
X-S10's focus lever, MENU/OK and DISP/BACK.

Each option is committed natively (lib/menu's item, `camera.verify_option`) and read back from
`menu_animations_enabled`. The guide ends on ON, the default.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav

SET_UP, SCREEN_SET_UP, ROW = 'SET UP', 'SCREEN SET-UP', 'MENU ANIMATIONS'
HIDDEN = ('MENU ANIMATIONS is not shown on X-Processor 4 without the XP4 Focalized UI root accessor Focalized_root '
          '(focalized-ui/xt3_root.c), which its row asks for beside the X-Processor Plus FM_XppFocal_root')


@walkthrough('Choose MENU ANIMATIONS on the X-S10', role='test')
def animations_row(camera, guide):
    assert 'Focalized_root' in camera.symbols, HIDDEN
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, SCREEN_SET_UP)
    nav.goto_row(camera, ROW)
    assert nav.focused(camera) == (ROW, 'ON'), nav.focused(camera)
    choices = nav.walk_picker(camera, guide, ROW, lambda: nav.mod_int(camera, 'menu_animations_enabled'),
                              {'OFF': 0, 'ON': 1})
    assert sorted(choices) == ['OFF', 'ON'], choices
    assert camera.focal_health().error == 0
    nav.leave_group(camera)
    with guide.step('Close the menu'):
        nav.close_page(camera)
