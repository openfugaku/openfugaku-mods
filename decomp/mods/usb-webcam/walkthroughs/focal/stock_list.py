"""USB WEBCAM in stock's own CONNECTION SETTING list, which the photographer can get to from CONNECTION MODE.

MENU opens the Focal page, and its USB WEBCAM row has its own guide (menu.py). MENU/OK on the page's CONNECTION MODE row
hands over to stock's menu, and a key pressed on that way stops in stock's CONNECTION SETTING list, with USB WEBCAM as a
row of it. (DISP/BACK out of the CONNECTION MODE list led there too, until it led back to the page.) Stock's key
actions open a row of that list by its key and did not know the mod's: RIGHT did nothing, and MENU/OK went back to SET UP
instead of opening OFF and ON (emulator; a photographer reported the row going back on an X-S10, 2026-12-26).

Stock's own row in the same list, CONNECTION MODE, says what each key has to do: the same steps are walked on it and on
USB WEBCAM. Then both values are chosen, one through each key, and the row's variable is read back."""
import struct

from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff
from decomp.mods.focalized_ui.xs10.walkthroughs.stock_handoff import leave_stock
from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt4_212.stock_menu import StockMenu
from .connection import stop_in_connection_list

ITEM = 'usb_webcam_item'
OFF, ON = 0, 1
UI_SETP_PC_CONNECTION = 0x1a8           # the setting of stock's CONNECTION MODE list


def stock_list(camera):
    """CONNECTION MODE from the Focal page, and a key on the way there: stock's menu, its CONNECTION SETTING list, the
    CONNECTION MODE list and the rows of the first."""
    menu = StockMenu(camera)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    labels = nav.row_labels(camera)
    rows = [at for at, label in enumerate(labels) if label.startswith('CONNECTION MODE')]
    assert len(rows) == 1, labels
    nav.goto_index(camera, rows[0])

    def modes():
        """The CONNECTION MODE lists among the children of the open table: one in the CONNECTION SETTING list."""
        return [row['child'] for row in camera.menu_table(menu.node())
                if row['child'] and struct.unpack('<H', camera.read(row['child'] + 4, 2))[0] == UI_SETP_PC_CONNECTION]

    page = stop_in_connection_list(camera, menu, lambda: len(modes()) == 1)
    popup, = modes()
    rows = camera.menu_table(page)
    return menu, page, popup, rows


def opens(camera, menu, page, key, child):
    """`key` on the highlighted row opens its value list `child`."""
    row = menu.cursor()
    camera.press(key, until=lambda: menu.node() != page, description=f'{key} to open row {row}')
    assert menu.node() == child, f'{key} on row {row} went to {menu.node():#x}, not its value list {child:#x}'


def choose(camera, menu, page, key, child, value):
    opens(camera, menu, page, key, child)
    assert menu.cursor() == nav.local_int(camera, 'usb_webcam_row'), menu.cursor()
    menu.move_to(value)
    menu.choose(page)
    camera.wait_until(lambda: nav.local_int(camera, 'usb_webcam_row') == value, f'USB WEBCAM to be {value}')


@walkthrough("USB WEBCAM opens and is chosen in stock's own CONNECTION SETTING list, after CONNECTION MODE",
             role='test')
def after_connection_mode(camera, guide):
    camera.set_mode_dial('A')
    assert nav.local_int(camera, 'usb_webcam_row') == OFF
    with guide.step("MENU/OK on the page's CONNECTION MODE and a key on the way: stock's CONNECTION SETTING list"):
        menu, page, mode, rows = stock_list(camera)
    key = menu.row_key(ITEM)
    stock = [row['child'] for row in rows].index(mode)
    webcam = [row['key'] for row in rows].index(key)
    assert webcam == stock + 1, (stock, webcam)
    popup = rows[webcam]['child']

    for name, row, child in (('CONNECTION MODE', stock, mode), ('USB WEBCAM', webcam, popup)):
        menu.move_to(row)
        for control in ('right', 'ok'):
            with guide.step(f'{name}: {control.upper()} opens its value list'):
                opens(camera, menu, page, control, child)
            menu.back(page)                     # DISP/BACK returns to the row
            assert menu.cursor() == row, (menu.cursor(), row)
    assert nav.local_int(camera, 'usb_webcam_row') == OFF
    with guide.step('MENU/OK, ON: the webcam is on'):
        choose(camera, menu, page, 'ok', popup, ON)
    with guide.step('RIGHT, OFF: the webcam is off'):
        choose(camera, menu, page, 'right', popup, OFF)
    leave_stock(camera)
