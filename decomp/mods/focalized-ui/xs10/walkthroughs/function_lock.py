"""X-S10 3.11: SET UP > BUTTON/DIAL SETTING > LOCK > FUNCTION SELECTION in the Focal menu.

Stock's MENU/OK on a box first stores what the lock holds, then flips the box (0x020e83bc calls 0x0117f478): setting
0x70e, bank +0xd23, is the shooting mode in use (bFlockKeyRecmode in stock's log). LOCK SETTING > SELECTED FUNCTION with
the SHOOTING MODE box on keeps the camera in that mode whatever the dial says. The Focal page flipped the box only, so
the byte kept the mode of an earlier lock, or 0.

`selection_boxes` presses the SHOOTING MODE box at two positions of the mode dial. The bytes are what stock's own menu
stored for the same keys (stock boot of this emulator)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

BANK = 0x01b60504                       # stock's live settings bank
HELD_MODE = BANK + 0xd23                # setting 0x70e
MODES = {'M': 3, 'A': 2}                # dial position: the byte stock stores
SHOOTING_MODE = BANK + 0xd27            # the first box of the list, setting 0x2cb: 0 is on


def _to_boxes(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    for group in ('BUTTON/DIAL SETTING', 'LOCK', 'FUNCTION SELECTION'):
        nav.enter_group(camera, group)
    nav.goto_index(camera, 0)


@walkthrough('A box of LOCK > FUNCTION SELECTION stores the shooting mode the lock holds on the X-S10', role='test')
def selection_boxes(camera, guide):
    held = lambda: camera.read(HELD_MODE, 1)[0]
    box = lambda: camera.read(SHOOTING_MODE, 1)[0]
    start = box()
    for dial, mode in MODES.items():
        camera.set_mode_dial(dial)
        assert held() != mode, (dial, held())
        _to_boxes(camera)
        assert held() != mode, (dial, 'opening the list stored it')
        for wanted in (start ^ 1, start):
            camera.press('menu_ok', until=lambda: box() == wanted, description=f'the box to store {wanted}')
            with guide.step(f'At {dial}: the SHOOTING MODE box stores {wanted}'):
                assert held() == mode, (dial, held(), mode)
        while nav.state(camera).depth:
            nav.leave_group(camera)
        nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
