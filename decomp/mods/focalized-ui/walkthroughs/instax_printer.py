"""instax PRINTER CONNECTION SETTING edits the printer's SSID, then its password, one digit a field."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files

from .stock_row_parity import PHOTOS, _focus_row, _open_playback_menu

PRINTER_CONNECTION = ref(menu=0xb1)
PRINTER_PRINT = 194  # UI_MENUCOM_ITEM_PLAY_INSTAX
SSID = (1, 2, 3, 4, 5, 6, 7, 8)
PASSWORD = (9, 0, 1, 2)


def _fields(camera):
    menu = camera.menu()
    assert menu['screen_kind'] == 'editor', menu['screen_kind']
    return tuple(row['current_value'] for row in menu['raw_items'])


def _enter(camera, digits, unset):
    """Keys `digits` on a page that was never set, where stock and Focal show `unset` in every field."""
    assert _fields(camera) == (unset,) * len(digits), _fields(camera)
    for field, digit in enumerate(digits):
        for _ in range((digit - unset) % 10):
            camera.press('up', navigation=True, capture=False)
        if field + 1 < len(digits):
            camera.press('right', navigation=True, capture=False)
    assert _fields(camera) == tuple(digits), _fields(camera)


@walkthrough('Set the instax printer SSID and password', role='test', feature='focalized_ui')
def printer_connection(camera, guide):
    camera.open_menu_item(PRINTER_CONNECTION)
    with guide.step('PRINTER CONNECTION SETTING opens on the SSID digits'):
        assert len(_fields(camera)) == len(SSID)
    _enter(camera, SSID, 0)
    camera.press('ok', navigation=True)
    with guide.step('OK sets the SSID and shows the password digits'):
        assert len(_fields(camera)) == len(PASSWORD)
    _enter(camera, PASSWORD, 1)
    camera.press('ok', navigation=True)
    with guide.step('OK sets the password and returns to CONNECTION SETTING'):
        assert camera.menu()['screen_kind'] != 'editor'
    camera.open_menu_item(PRINTER_CONNECTION)
    with guide.step('The SSID reopens as set'):
        assert _fields(camera) == SSID
    camera.press('ok', navigation=True)
    with guide.step('The password reopens as set'):
        assert _fields(camera) == PASSWORD
    camera.return_to_shooting()


@card_files(PHOTOS)
@walkthrough('Setting the instax printer enables instax PRINTER PRINT', role='test', feature='focalized_ui')
def print_row(camera, guide):
    """Stock dims the row until the SSID and the password have all their digits; the password here has a 0."""
    camera.open_menu_item(PRINTER_CONNECTION)
    for digits, unset in ((SSID, 0), (PASSWORD, 1)):
        _enter(camera, digits, unset)
        camera.press('ok', navigation=True)
    camera.return_to_shooting()
    _open_playback_menu(camera, guide)
    _focus_row(camera, PRINTER_PRINT)
    with guide.step('DOWN reaches instax PRINTER PRINT'):
        assert camera.menu()['selected_item']['value'] == PRINTER_PRINT
    camera.press('back', navigation=True, capture=False)
