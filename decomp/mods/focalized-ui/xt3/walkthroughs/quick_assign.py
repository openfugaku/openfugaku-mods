"""X-T3 5.11: EDIT/SAVE QUICK MENU on the Focal Q screen lists the functions stock's own EDIT/SAVE QUICK MENU lists, opens on
the function the tile holds, and a row chosen there stores what stock's own list stores.

Stock keeps the 16 tiles in properties 0x241 to 0x250 (bank 0 bytes 0x22f to 0x23e) as function ids. Its own list
of the functions a tile can hold is RECMENU_QMENU_SELECT1_TBL (`quick_menu_item_table`, 31 rows); a row's key is a
row of the slot properties' conversion table, whose word 0 is the function id. The list of selectable functions
(QUICK_SELECTABLE_TBL, 44 rows, property 9) is keyed otherwise.

`CHOICES` is the reference: stock's own SET UP > BUTTON/DIAL SETTING > EDIT/SAVE QUICK MENU screen on a stock boot
(strict emulator run, 2026-12-22, no mods). On the first tile and then the second, MENU/OK opened stock's function
list, DOWN or UP and MENU/OK chose a neighbor function; the run recorded the tile (the grid's cursor), the row the
list opened on and the row chosen (the list's cursor), and the bank 0 bytes (0x0181c3a0 on) that differed after the
choice: one byte each time. An earlier stock run on the same screen went once around the list on the first tile:
DOWN from row 30 lands on row 0, so the list has 31 rows.
`python -m tools.sd_boot.xp4_settings_watch record-stock --firmware xt3-511 --out REF.json` runs that screen again
and prints each choice.

Before the fix the list was the 44 selectable functions and a chosen row's key went to the slot as it was: the
tile took another function, or stock refused the key and the tile kept its own.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_quick_assign as quick
from emulator.viewer.xt3_511.focalized_ui_menu import OPEN_QUICK

BANK, BANK_BYTES = 0x0181c3a0, 0x1000
FIRST_SLOT = 0x22f
# Tile, row the list opened on, step, row chosen, bank 0 offset of the byte changed, its value before and after.
CHOICES = (quick.StockChoice(0, 14, 'down', 15, 0x22f, 17, 20),
           quick.StockChoice(0, 15, 'down', 16, 0x22f, 20, 23),
           quick.StockChoice(0, 16, 'up', 15, 0x22f, 23, 20),
           quick.StockChoice(0, 15, 'up', 14, 0x22f, 20, 17),
           quick.StockChoice(1, 15, 'down', 16, 0x230, 20, 23),
           quick.StockChoice(1, 16, 'up', 15, 0x230, 23, 20))
BODY = quick.QuickTiles(bank=BANK, bank_bytes=BANK_BYTES, rows=31,
                        slots=tuple(range(FIRST_SLOT, FIRST_SLOT + 16)))


def _quick_open(camera):
    return camera.focalized_ui_menu.state(camera.board).open_page == OPEN_QUICK


@walkthrough('Give Q tiles other functions on the X-T3', role='test')
def quick_assign(camera, guide):
    start = camera.read(BANK, BANK_BYTES)
    camera.press('quick', until=lambda: _quick_open(camera), description='Q to open')
    with guide.step('Q opened', ', '.join(title for title in quick.titles(camera) if title)):
        assert camera.quick_state().tiles, camera.quick_state().tiles
    quick.check_choices(camera, guide, BODY, CHOICES)
    with guide.step('Every tile holds its own function again'):
        assert camera.read(BANK, BANK_BYTES) == start
    camera.press('back', until=lambda: not _quick_open(camera), description='BACK to close Q')
