"""Rows whose opening and leaving follow stock's own menu."""
from io import BytesIO

from fujimod.walkthroughs import ref, walkthrough
from PIL import Image
from tools.walkthroughs.fixtures import card_files

from .menu_walk import _step

SLIDE_SHOW, RESIZE, TRANSFER_ORDER = 192, 187, 182
TRANSFER_ORDER_LIST = 817
PLAYBACK_MODE = 4
MF_ASSIST = ref(menu='ui_shooting_menu_node', key=0x82)
TIME_DIFFERENCE = ref(menu='ui_setup_menu_node', key=0x98)


def _photo():
    out = BytesIO()
    Image.new('RGB', (160, 120), (90, 120, 150)).save(out, 'JPEG')
    return out.getvalue()


PHOTOS = {'DCIM/100_FUJI/DSCF0001.JPG': _photo()}


def _open_playback_menu(camera, guide):
    with _step(guide, "Open PLAYBACK MENU"):
        # Boot and playback each finish their queued work first; a MENU sent
        # earlier is dropped.
        camera.board.run(60_000_000)
        camera.tap_physical("playback_button", navigation=False, screens=None)
        camera.board.run(80_000_000)
        camera.press("menu", navigation=True, capture=False)
        _wait_menu(camera, "PLAYBACK MENU", lambda menu:
            menu["owner"] == "focalized-ui" and menu["screen_kind"] == "list")


def _focus_row(camera, key):
    for _ in range(32):
        if camera.menu()["selected_item"]["value"] == key:
            return
        camera.press("down", navigation=True, capture=False)
    raise AssertionError(f"playback row {key} not reached")


def _wait_menu(camera, description, predicate):
    camera.wait_until(lambda: camera.menu_is_open() and predicate(camera.menu()),
                      description, seconds=15, track_frames=False)
    return camera.menu()


@card_files(PHOTOS)
@walkthrough("SLIDE SHOW and RESIZE open on stock's row", role="test", feature="focalized_ui")
def popup_opening_row(camera, guide):
    _open_playback_menu(camera, guide)
    # Stock xe2s-111 opens SLIDE SHOW on its fifth row and RESIZE on its
    # second (MENU STYLE STOCK, same emulator boot).
    for key, label, row in ((SLIDE_SHOW, "SLIDE SHOW", 4), (RESIZE, "RESIZE", 1)):
        _focus_row(camera, key)
        with _step(guide, f"Open {label}"):
            camera.press("ok", navigation=True, capture=False)
            menu = _wait_menu(camera, f"{label} popup",
                              lambda menu: menu["screen_kind"] == "popup")
            assert menu["owner"] == "focalized-ui", menu["owner"]
            assert menu["cursor"] == row, (label, menu["cursor"])
        with _step(guide, f"DISP/BACK closes {label}"):
            camera.press("back", navigation=True, capture=False)
            _wait_menu(camera, "PLAYBACK MENU after " + label, lambda menu:
                menu["screen_kind"] == "list" and menu["selected_item"]["value"] == key)


@card_files(PHOTOS)
@walkthrough("DISP/BACK from TRANSFER ORDER returns to the Focal PLAYBACK MENU",
             role="test", feature="focalized_ui")
def transfer_order_back(camera, guide):
    _open_playback_menu(camera, guide)
    _focus_row(camera, TRANSFER_ORDER)
    with _step(guide, "Open TRANSFER ORDER"):
        camera.press("ok", navigation=True, capture=False)
        _wait_menu(camera, "stock's TRANSFER ORDER list", lambda menu:
            menu["owner"] == "stock" and menu["setting_id"] == TRANSFER_ORDER_LIST)
    with _step(guide, "DISP/BACK returns to the PLAYBACK MENU"):
        camera.press("back", navigation=True, capture=False)
        _wait_menu(camera, "Focal PLAYBACK MENU", lambda menu:
            menu["owner"] == "focalized-ui" and menu["screen_kind"] == "list"
            and menu["selected_item"]["value"] == TRANSFER_ORDER)


@walkthrough("A page's setting choice closes the page as stock's does",
             role="test", feature="focalized_ui")
def page_choice_closes(camera, guide):
    # MF ASSIST: STANDARD, TIME DIFFERENCE: HOME. Stock xe2s-111 applies the
    # choice and returns to the list on the row that opened the page.
    for page, label in ((MF_ASSIST, "MF ASSIST"), (TIME_DIFFERENCE, "TIME DIFFERENCE")):
        camera.open_menu_item(page)
        _wait_menu(camera, label + " page", lambda menu: menu["screen_kind"] != "list"
                   and menu["cursor"] == 0)
        with _step(guide, f"Choose the first row of {label}"):
            camera.press("ok", navigation=True, capture=False)
            menu = _wait_menu(camera, "the list after " + label, lambda menu:
                menu["screen_kind"] == "list"
                and menu["selected_item"]["value"] == page.key)
            assert menu["owner"] == "focalized-ui", menu["owner"]
        camera.return_to_shooting()
