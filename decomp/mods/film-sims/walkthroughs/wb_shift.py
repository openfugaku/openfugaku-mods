"""WB SHIFT on an X100VI film: the still's white balance factors are the X100VI's words (lib/film-engine/exr2/wb-shift)."""
from tools.walkthroughs.target import stock_setting_row
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.per_theme import in_stock_style
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs
from tools.walkthroughs.films.catalog import CARD_FILES, catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.films.selection import selected_film
from .prepared import CARD_FILMS

STEPS = 9
# X100VI 1.31 factor words at R +9 and B -9; the X-E2S's own are 1824 and 575.
RED_PLUS_9, BLUE_MINUS_9 = 1896, 587


# The selector's right key opens WB SHIFT from stock's list; Focalized UI has its own page.
@in_stock_style
@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@ordinary_still_inputs
@walkthrough("WB SHIFT on ETERNA takes the X100VI's steps")
def eterna_wb_shift(camera, guide):
    eterna = 14                                    # lib/films identity: Eterna
    wait_loaded(camera, CARD_FILMS)
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose_film(camera, guide, next(i for i, entry in enumerate(catalog(camera).films) if entry.value == eterna))
    camera.return_to_shooting()
    assert selected_film(camera) == eterna
    # WHITE BALANCE's key is per body (X70 0x1f, X100T 0x1e).
    row = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_WB', firmware=camera.catalog.firmware_id)
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    white_balance = camera.menu()['pointer']
    camera.press('right')
    with guide.step('Press the selector right to open WB SHIFT, then right and down nine times each'):
        assert camera.menu()['pointer'] != white_balance
        for key in ('right', 'down'):
            for _ in range(STEPS):
                camera.press(key)
    camera.press('menu')
    camera.return_to_shooting()
    camera.take_photo()
    with guide.step("The photograph's white balance takes the X100VI's R +9 and B -9 factors"):
        applied = camera.word(camera.symbols['film_wb_shift_applied'])
        guide.report['wb_shift_applied'] = [applied & 0xffff, applied >> 16]
        assert guide.report['wb_shift_applied'] == [RED_PLUS_9, BLUE_MINUS_9], guide.report['wb_shift_applied']
    camera.half_press_shutter()
    camera.return_to_shooting()
