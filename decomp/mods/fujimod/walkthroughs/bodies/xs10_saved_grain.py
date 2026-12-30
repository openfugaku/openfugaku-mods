"""X-S10 3.11: a grain strength the old film-grain saved becomes the camera's own GRAIN EFFECT, once (../../../lib/stock-settings/xpp/saved-grain).

Everything is read from stock: the stored bytes of the setting (one for P, S, A and M, one for each of C1 to C4) and where
the ROUGHNESS wheel of stock's own GRAIN EFFECT page stands. The guide starts at AUTO, the emulator's position at power-on:
there stock works with OFF whatever is stored, so a hand-over that looks at the value in use takes its own success for a
refusal and keeps the saved strength for the next start.

`restart_with_sd_card` starts a fresh board: its stored setting is OFF, as the photographer left it, and the SD card holds
the files the camera wrote. Whether stock keeps the value over power-off is not what this guide checks."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.fixtures import card_files

from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff
from decomp.mods.focalized_ui.xs10.walkthroughs import own_menu as own
from emulator.viewer.xs10_311 import focal_nav as nav

GRAIN, GRAIN_ROW = 0xd3, 0x117          # UI_SETP_GRAIN, and GRAIN EFFECT's key in stock's I.Q. list
ROUGHNESS = 0x0153cc40                  # the table of the wheel stock's GRAIN EFFECT page opens on
LIVE, C1, C_STEP, C_BANKS = 0x30a, 0x8e8e, 0x1fc, 4     # stock's getter 0x0113b028: its bytes in settings bank 0
STRENGTHS = 'STRONG', 'WEAK', 'OFF'     # the rows of the setting, and of stock's ROUGHNESS wheel
KEPT = {'menu': {'style': 'stock'}, 'halation': {'color': 'red'}}     # the Focal menu's look the helpers know, and a bystander
SAVED = {'grain': {'roughness': 'weak', 'size': 'large'}, **KEPT}


def stored(camera):
    """What stock has stored: (for P, S, A and M, [for C1 to C4])."""
    bank = int(camera.target['audit']['persistent']['settings_bank0']['address'], 16)
    table = camera.u32(camera.symbols['setp_conv_tables'] + 4 * GRAIN)
    names = {camera.u32(table + 16 * row): name for row, name in enumerate(STRENGTHS)}
    return names[camera.read(bank + LIVE, 1)[0]], [names[camera.read(bank + C1 + C_STEP * i, 1)[0]] for i in range(C_BANKS)]


def started(camera, strength):
    """The settings are read from the card and nothing is left to hand over; stock has `strength` stored, C1 to C4 OFF."""
    def done():
        document = saved_settings.saved(camera)
        return document and 'grain' not in document and document
    handoff.until(camera, done, 10, 'SETTINGS.JSN without the old strength')
    assert done() == KEPT, done()
    assert stored(camera) == (strength, ['OFF'] * C_BANKS), stored(camera)


def own_iq_list(camera):
    """The camera's own I.Q. list: DISP/BACK while the first row stock runs itself is handed over stops the walk there."""
    nav.open_page(camera)
    nav.rail_to(camera, own.IQ)
    for _ in range(nav.state(camera).rows):
        if nav.focused(camera)[0] == 'WHITE BALANCE': break
        own.press(camera, 'down', 'the next row', .4)
    assert nav.focused(camera)[0] == 'WHITE BALANCE', nav.focused(camera)
    handoff.stop_in_stock(camera, lambda: camera.menu_open() and own.node(camera) == own.IQ_LIST)


def in_stock(camera, *strengths):
    """Stock's own GRAIN EFFECT page opens with ROUGHNESS on the first of `strengths`. Each further one, lower in the wheel,
    is taken with MENU/OK, and the page opens on it then. Then back out of the menu."""
    own_iq_list(camera)
    own.to_row(camera, GRAIN_ROW)
    for strength, choose in zip(strengths, (*strengths[1:], None)):
        own.press(camera, 'right', 'GRAIN EFFECT')
        assert own.node(camera) == ROUGHNESS, f'no ROUGHNESS wheel: {own.node(camera):#x}, {camera.state()}'
        assert camera.cursor_row() == STRENGTHS.index(strength), (strength, camera.cursor_row())
        while choose and camera.cursor_row() < STRENGTHS.index(choose):
            own.press(camera, 'down', 'the next strength', .4)
        own.press(camera, own.OK if choose else 'back', 'back to the list')
        own.in_list(camera, 'after GRAIN EFFECT')
    own.press(camera, 'back', 'out of the menu', 1.5)
    assert not camera.menu_open(), camera.state()


@walkthrough("A grain strength saved by the old film-grain becomes the camera's own GRAIN EFFECT once, on the X-S10", role='test')
@card_files({saved_settings.SETTINGS: json.dumps(SAVED).encode()})
def saved_strength(camera, guide):
    with guide.step('Start at AUTO with WEAK saved: the camera has WEAK for P, S, A and M, and the saved strength is gone'):
        started(camera, 'WEAK')
    camera.set_mode_dial('M')
    with guide.step("The camera's own GRAIN EFFECT page stands on WEAK; choose OFF there"):
        in_stock(camera, 'WEAK', 'OFF')
        assert stored(camera)[0] == 'OFF', stored(camera)
    with guide.step('Switch the camera off and start it again: GRAIN EFFECT stays OFF'):
        camera.restart_with_sd_card()
        own.wait(camera, 3)
        started(camera, 'OFF')
