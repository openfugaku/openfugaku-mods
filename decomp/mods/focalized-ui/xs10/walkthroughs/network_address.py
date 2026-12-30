"""X-S10 3.11: a manual network address set from the Focal menu.

SET UP > CONNECTION SETTING > NETWORK SETTING > WIRELESS IP ADDRESS SETTING lists AUTO and MANUAL. MANUAL opens IP
ADDRESS, NETMASK and GATEWAY ADDRESS, three rows that open one page of four numbers: the page is for the row MENU/OK
was pressed on. On a stock boot of the emulator (no mods, dial M, 2026-12-24) DOWN to MANUAL stores +0x1b4 of the
settings bank at once, and one step up on NETMASK's first number stores +0x1b9; MENU/OK keeps it.

As a Focal page the list was as deep as the page goes: MENU/OK did nothing on either row. Its setting (0x1bd) is in
FOCAL_XT3_MENU_STOCK_LISTS, so MENU/OK opens stock's list."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from .stock_handoff import leave_stock, stock_setting, stock_shows

ADDRESS_SETTING, MANUAL_ITEM = 0x1bd, 0x1be   # UI_SETP_ADDRESS_SETTING, UI_SETP_ADDRESS_SETTING_MANUAL_ITEM
FIRST_NUMBER = 0x1c0                          # UI_SETP_ADDRESS_SETTING_MANUAL_1OCTET_VAL
ADDRESS_BYTES = slice(0x1b4, 0x1c1)           # AUTO or MANUAL, then the three addresses, in the settings bank
MANUAL, NETMASK = 0x1b4, 0x1b9


def _address(camera):
    bank = camera.target['audit']['persistent']['settings_bank0']
    start = ADDRESS_BYTES.start
    data = camera.read(int(bank['address'], 16) + start, ADDRESS_BYTES.stop - start)
    return {start + index: value for index, value in enumerate(data)}


def _changed(before, after):
    return {at: (before[at], after[at]) for at in before if before[at] != after[at]}


@walkthrough('Set the NETMASK of a manual network address from the Focal menu on the X-S10', role='test')
def netmask(camera, guide):
    camera.set_mode_dial('M')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    nav.enter_group(camera, 'NETWORK SETTING')
    nav.goto_row(camera, 'WIRELESS IP ADDRESS SETTING')
    start = _address(camera)
    handoff.press_ok(camera, lambda: stock_shows(camera, ADDRESS_SETTING), "stock's AUTO and MANUAL")
    with guide.step("MENU/OK on WIRELESS IP ADDRESS SETTING: stock's list"):
        assert _address(camera) == start, _changed(start, _address(camera))
    camera._menu_cursor(1, 'MANUAL')
    camera.press('menu_ok', until=lambda: stock_setting(camera) == MANUAL_ITEM, description='IP ADDRESS SETTING')
    camera._menu_cursor(1, 'NETMASK')
    camera.press('menu_ok', until=lambda: stock_setting(camera) == FIRST_NUMBER, description='the four numbers')
    camera._menu_key('8DIR_U')
    with guide.step('NETMASK, its first number one step up'):
        pass
    camera.press('menu_ok', until=lambda: stock_setting(camera) == MANUAL_ITEM, description='IP ADDRESS SETTING')
    with guide.step('MENU/OK keeps it: NETMASK alone changed'):
        assert _changed(start, _address(camera)) == {MANUAL: (0, 1), NETMASK: (0, 1)}, \
            _changed(start, _address(camera))
    leave_stock(camera)
