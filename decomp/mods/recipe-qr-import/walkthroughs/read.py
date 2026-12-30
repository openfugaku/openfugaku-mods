"""Exercise imported recipe and held-image choices through native input."""

from tools.walkthroughs.card_json import card_json
import base64
import json
from io import BytesIO

import numpy as np
from PIL import Image
import zxingcpp

from emulator.viewer.shutter import physical_shutter
from emulator.x70_capture_state import FRAME_OBJECT
from fujimod.walkthroughs import ref, walkthrough
from decomp.mods.recipes.walkthroughs import _xpp
from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD, document
from decomp.mods.recipes.walkthroughs._helpers import status, wait_card
from tools.focalized_ui.drawn_text import drawn_texts as focal_texts
from tools.focalized_ui.host_status import host_status_addresses
from tools.focalized_ui.row_query import app_row
from tools.walkthroughs.display import capture_display
from tools.walkthroughs.drive import open_drive_menu
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.photos import PhotoInventory, completed_capture_photos
from tools.walkthroughs.text_entry import shown_texts

RECIPE = document(2, "Soft Color", protected=True, highlight=-1, color=-2, sharpness=-1, white_balance_red=1)
PATH = "FUJIMOD/CSETTING/SOFTC000.JSN"
WIDTH, HEIGHT = 720, 480
STOCK_DRIVE_KEYS = (0, 1, 7, 8, 6, 9, 5, 15, 13)


def set_scene(camera, recipe=None, *, settings_id=None):
    scene = Image.new("RGB", (WIDTH, HEIGHT), (120, 120, 120))
    if recipe is not None:
        raw = json.dumps(recipe, separators=(",", ":")).encode()
        bits = "".join(f"1{byte:08b}" for byte in raw)
        bits += "0" * (-len(bits) % 8)
        compressed = int(bits, 2).to_bytes(len(bits) // 8, "big")
        payload = base64.urlsafe_b64encode(compressed).rstrip(b"=").decode()
        if settings_id is None:
            url = f"https://fujimod.com/recipe#?v1={payload}"
        else:
            url = f"https://fujimod.com/settings#?v1={payload}&id={settings_id}"
        code = zxingcpp.create_barcode(url, zxingcpp.BarcodeFormat.QRCode)
        raster = Image.fromarray(np.asarray(zxingcpp.write_barcode_to_image(code, scale=5)))
        scene.paste(raster, ((WIDTH - raster.width) // 2, (HEIGHT - raster.height) // 2))
    camera.set_scene_rgb(WIDTH, HEIGHT, scene.tobytes())


def focus_focal_scanner(camera, drive_keys, *, check_icon):
    ui = camera.focalized_ui_menu

    def drive_page():
        if not (ui.open(camera.board) and camera.focalized_ui_display.owns_display(camera.board)):
            return None
        page = ui.snapshot(camera.board)
        if page and page.popup_open and page.text(page.title) == "DRIVE":
            return page
        return None

    camera.press("drive", navigation=True, capture=False)
    camera.wait_until(drive_page, "Focalized UI DRIVE picker", seconds=15, track_frames=False)
    options = [row["value"] for row in camera.menu()["raw_items"]]
    prefix = [0, 1, 7, 8, 6, 9, 5, 15 << 16, (15 << 16) | 1, 13]
    appended = sorted(key for key in drive_keys if key >= 32)
    if "FM_customSettingsBkt_driveKey" in camera.symbols:
        custom = camera.word("FM_customSettingsBkt_driveKey")
        if custom in appended:
            appended.remove(custom)
            prefix.insert(2, (custom << 16) | 1)
    assert options[:len(prefix)] == prefix, options
    assert [key >> 16 for key in options[len(prefix):]] == appended, options
    scanner = (drive_keys[-1] << 16) | 1
    select_value(camera, scanner)
    page = drive_page()
    assert page and page.popup_focused == options.index(scanner)
    assert page.text(page.popup_focused_label) == "QR CODE SCANNER"
    if check_icon:
        row = app_row(camera.board, camera.symbols, page.popup_focused, option=True)
        assert row is not None and row.icon_vector, "QR scanner artwork is missing"
        frame = camera.capture()
        png = frame.png()
        (camera.output / "drive-qr-choice.png").write_bytes(png)
        page = drive_page()
        assert page and page.text(page.popup_focused_label) == "QR CODE SCANNER"
        # Locate the rendered focus band independently of the generic sheet geometry.
        frame_image = Image.open(BytesIO(png))
        # The saved shooting mode stays marked red while focus moves to QR.
        red, green, blue = np.asarray(frame_image.convert("RGB"))[:, :4].T
        assert np.count_nonzero((red > 140) & (green < 64) & (blue < 64)) >= 60
        pixels = np.asarray(frame_image.convert("L"))
        band = np.flatnonzero(pixels[:, 80] > 220)
        assert abs(len(band) - HEIGHT / len(options)) <= 1 and np.all(np.diff(band) == 1), band
        center = int(band[0]) + len(band) // 2
        icon = pixels[center - 16:center + 16, 12:56]
        assert np.count_nonzero(icon < 60) >= 100, "QR scanner icon is missing"


def focus_stock_scanner(camera, keys, setting, *, check_icon):
    open_drive_menu(camera, "native DRIVE menu")

    seen = []
    for _ in range(len(keys)):
        current = camera.menu()["setting_id"]
        seen.append(current)
        if current == setting:
            break
        camera.press("down")
    assert seen[-1] == setting, (setting, seen)
    if check_icon:
        camera.advance(100_000_000)
        camera.wait_until(lambda: camera.render_probe()["ui_idle"], "DRIVE redrawn")
        frame = camera.capture()
        image = Image.open(BytesIO(frame.png()))
        row_top = 40 * (len(keys) - 1)
        icon = np.asarray(image.convert("L"))[row_top + 6:row_top + 34, 12:54]
        assert np.count_nonzero(icon < 80) >= 100, "QR scanner icon is missing"
        (camera.output / "drive-qr-choice.png").write_bytes(frame.png())


def select_scanner(camera, *, check_icon=False):
    item = camera.inventory.items[camera.symbols["recipe_qr_scan_item"]]
    setting = camera.setting_id(item)
    count = camera.word("x70_drive_mode_count")
    children = camera.symbols["x70_drive_children"]
    keys = [camera.word(children + 8 * index) for index in range(len(STOCK_DRIVE_KEYS) + count)]
    assert tuple(key for key in keys if key < 32) == STOCK_DRIVE_KEYS, keys
    last_leaf = camera.word(children + 8 * (len(keys) - 1) + 4)
    assert camera.word(last_leaf + 8) == setting, "QR CODE SCANNER must be the last DRIVE row"

    if "Focalized_openDriveShortcut" in camera.symbols and camera.word("x70_menu_style_selected") == 5:
        focus_focal_scanner(camera, keys, check_icon=check_icon)
    else:
        focus_stock_scanner(camera, keys, setting, check_icon=check_icon)
    camera.press("menu")
    try:
        camera.wait_until(lambda: camera.word("ui_input_settings") == 0x1f,
                          "native Multiple Exposure shooting mode")
        camera.return_to_shooting()
    except TimeoutError as error:
        raise AssertionError({
            "drive_request": camera.word("ui_input_settings"),
            "drive_cursor_active": camera.word(
                camera.symbols["menu_cursor"] + camera.inventory.menu["cursor_active"]),
            "record_controller": camera.word(0x15e4f48) & 0xffff,
            "system_mode": camera.word(camera.catalog.data["observation"]["system_mode"]),
            "render": camera.render_probe(),
            "menu": camera.menu(),
            "text": shown_texts(camera),
        }) from error



def detect_when(camera, guide, index, label):
    camera.shooting_menu()
    apply_menu_choice(camera, guide, "recipe_qr_detect_when_item", index, label,
                      illustrate_path=False, capture_commit=False)
    camera.return_to_shooting()


def review_open(camera):
    return camera.word("FM_RecipeQr_reviewOpen") != 0


def wait_review(camera, *, screenshot=False, expected=()):
    display = camera.focalized_ui_display
    revisions = host_status_addresses(camera.symbols)

    def presented():
        if not review_open(camera) or not display.presented_after(camera.board, 0):
            return False
        requested = camera.word(revisions["requested"])
        return (requested == camera.word(revisions["presented"])
                and not display.assets_pending(camera.board))

    try:
        camera.wait_until(presented, "presented Focal UI QR scanner review", seconds=15)
    except TimeoutError as error:
        raise AssertionError({
            "review_open": review_open(camera),
            "requested": camera.word(revisions["requested"]),
            "presented": camera.word(revisions["presented"]),
            "assets_pending": display.assets_pending(camera.board),
        }) from error
    if expected:
        visible = focal_texts(camera.board, camera.symbols)
        assert set(expected) <= set(visible), visible
    if screenshot:
        settled = camera.board.virtual_ticks + 3_600_000
        camera.wait_until(lambda: camera.board.virtual_ticks >= settled and presented(),
                          "settled Focal confirmation", seconds=3, until_tick=settled)
        frame = capture_display(camera)
        assert frame is not None
        (camera.output / "focal-review.png").write_bytes(frame.png())


def wait_import(camera):
    def complete():
        catalog = status(camera)
        assert catalog["result"] >= 0, catalog
        return catalog["count"] == 8 and not catalog["busy"]

    try:
        camera.wait_until(complete, "recipe saved on the SD card", seconds=15)
    except TimeoutError as error:
        raise AssertionError({"recipe_catalog": status(camera), "displayed": shown_texts(camera),
                              "render": camera.render_probe()}) from error
    assert card_json(camera.card_file(PATH)) == RECIPE


def shutter(camera):
    with camera._input(), camera.pause_menu_probes():
        physical_shutter(camera.board, camera._shutter_stages(), camera.word,
                         camera.wait_until, FRAME_OBJECT, input_observer=camera.observe_input)


def prepare(camera, guide, *, check_icon=False):
    camera.prepare_still_capture()
    camera.set_focus_mode("mf")
    wait_card(camera, count=7)
    set_scene(camera)
    with guide.step("Select QR CODE SCANNER in DRIVE"):
        select_scanner(camera, check_icon=check_icon)


def review_xpp(camera, guide):
    """Scan RECIPE on the X-T20, whose scanner is IMPORT RECIPE's page, not a DRIVE setting."""
    camera.set_focus_mode("mf")
    with guide.fixture("A recipe QR code in front of the lens"):
        set_scene(camera, RECIPE)
    wait_card(camera, count=7)
    _xpp.open_root(camera, guide)
    _xpp.choose(camera, guide, "IMPORT RECIPE")
    _xpp.choose(camera, guide, "SCAN QR CODE")
    with guide.step("Review the recipe from live view"):
        _xpp.wait_shown(camera, "IMPORT", seconds=20)
        visible = _xpp.shown(camera)
        assert {"ADD RECIPE SOFT COLOR?", "IMPORT", "DISCARD"} <= set(visible), visible
        # Each value follows its label.
        for label, value in dict(FILM="ASTIA", DR="DR100", HIGHLIGHT="-1", COLOR="-2", SHARPNESS="-1",
                                 ISO="800", **{"WB R": "+1", "WB B": "0"}).items():
            assert visible[visible.index(label) + 1] == value, (label, visible)


def _import_xpp(camera, guide):
    with guide.step("Add the recipe to the library"):
        camera.press("menu")
        camera.wait_until(lambda: "ADD RECIPE SOFT COLOR?" not in _xpp.shown(camera), "the review closed", seconds=10)
        # recipes/xpp/catalog.c writes a recipe once the menu is closed.
        camera.return_to_shooting()
        wait_card(camera, count=8)
    # The X-T20 names the file after the recipe and writes its own document of the values.
    saved = json.loads(camera.card_file("FUJIMOD/CSETTING/SOFTCOLO.JSN"))
    for key in ("name", "description", "film_simulation", "highlight", "color", "sharpness"):
        assert saved.get(key) == RECIPE[key], (key, saved)
    assert saved["shooting"]["iso"] == RECIPE["shooting"]["iso"], saved
    assert saved["white_balance"]["shift_red"] == RECIPE["white_balance"]["shift_red"], saved
    guide.report["imported_recipe"] = saved


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough("Cancel a live-view recipe import", role="test")
def cancel_live(camera, guide):
    if _xpp.is_xpp(camera):
        review_xpp(camera, guide)
        with guide.step("Choose DISCARD"):
            camera.press("right")
            camera.press("menu")
            camera.wait_until(lambda: "ADD RECIPE SOFT COLOR?" not in _xpp.shown(camera), "the review closed", seconds=10)
        camera.return_to_shooting()
        wait_card(camera, count=7)
        return
    prepare(camera, guide, check_icon=True)
    with guide.step("Review and cancel the live-view import"):
        set_scene(camera, RECIPE)
        wait_review(camera, screenshot=True, expected=("Astia", "100%", "ADD TO LIBRARY"))
        camera.press("down", capture=False)
        camera.press("menu", capture=False)
        camera.wait_until(lambda: not review_open(camera), "cancel the live-view recipe review")
        wait_card(camera, count=7)


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough("Import a recipe from live view", role="hero", feature="recipe_qr_import",
             hero=ref(menu=_xpp.hero_row("recipe_qr_detect_when_item", xpp="import_recipe_action")))
def import_live(camera, guide):
    if _xpp.is_xpp(camera):
        review_xpp(camera, guide)
        _import_xpp(camera, guide)
        return
    prepare(camera, guide)
    detect_when(camera, guide, 2, "CONTINUOUS")
    with guide.step("Review the recipe from live view"):
        set_scene(camera, RECIPE)
        wait_review(camera, screenshot=True, expected=("Astia", "100%", "ADD TO LIBRARY", "CANCEL"))
    with guide.step("Add the recipe to the library"):
        camera.press("menu", capture=False)
        wait_import(camera)


@card_files(WRITABLE_CARD)
@walkthrough("Scan a recipe when focus locks", role="test")
def focus_lock(camera, guide):
    prepare(camera, guide)
    detect_when(camera, guide, 0, "FOCUS LOCK")
    with guide.step("Detect the recipe on a half-press with manual focus"):
        set_scene(camera, RECIPE)
        camera.advance(50_000_000)
        assert not review_open(camera)
        stage = camera._shutter_stages()
        with camera._input():
            stage("half_press")
            try:
                wait_review(camera)
            finally:
                stage("released")
        camera.press("back", capture=False)
        camera.wait_until(lambda: not review_open(camera), "close the focus-lock confirmation")


def inspect_remaining_values(camera):
    def scroll_position():
        frame = capture_display(camera)
        if frame is None:
            return None
        # The indicator sits in the right margin of the held-photo review.
        strip = Image.open(BytesIO(frame.png())).convert("L").crop((685, 52, 692, 259))
        whites = strip.point(lambda value: 255 if value == 255 else 0).getbbox()
        return whites[1] if whites is not None else None

    first = scroll_position()
    assert first is not None
    camera.press("right", capture=False)
    camera.wait_until(lambda: (current := scroll_position()) is not None and current > first,
                      "show the remaining recipe fields", seconds=5)
    camera.press("left", capture=False)
    camera.wait_until(lambda: scroll_position() == first,
                      "return to the first recipe fields", seconds=5)


def review_photo(camera, guide, choice, saved_count, *, include_recipe=False):
    prepare(camera, guide)
    detect_when(camera, guide, 1, "FULL PRESS")
    with guide.step(f"Choose {choice} after the full shutter press"):
        if include_recipe:
            set_scene(camera, RECIPE)
            camera.advance(50_000_000)
            assert not review_open(camera)
        inventory = PhotoInventory(camera.board)
        previous = inventory.poll()
        shutter(camera)
        wait_review(camera, screenshot=include_recipe, expected=("Astia", "100%") if include_recipe else ())
        if include_recipe:
            # The captured view can have the right text in its display list
            # while leaving late glyphs out of the retained color backing.
            frame = Image.open(camera.output / "focal-review.png").convert("L")
            title_tail = np.asarray(frame.crop((332, 8, 424, 44)))
            assert np.count_nonzero(title_tail < 50) >= 50, "Missing glyphs in the held recipe title"
            inspect_remaining_values(camera)
        if choice == "SAVE IMAGE":
            camera.press("down", capture=False)
        camera.press("menu", capture=False)
        if include_recipe:
            wait_import(camera)
        camera.wait_until(lambda: completed_capture_photos(camera, inventory, previous, saved_count)
                          is not None, "held photo review completes", seconds=15)


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough("Discard an ordinary shot during continuous QR scanning", role="test")
def discard_continuous(camera, guide):
    prepare(camera, guide)
    with guide.step("Take a photo without a QR code and discard it"):
        inventory = PhotoInventory(camera.board)
        previous = inventory.poll()
        shutter(camera)
        wait_review(camera, screenshot=True, expected=("SAVE IMAGE", "DISCARD"))
        # A panel centered on (0, 0) still exposes both labels and accepts input.
        with Image.open(camera.output / "focal-review.png") as image:
            center = np.asarray(image.convert("L"))[HEIGHT // 2 - 80:HEIGHT // 2 + 80]
            for x in (WIDTH // 2 - 240, WIDTH // 2 + 240):
                assert np.count_nonzero(center[:, x - 4:x + 4] > 165) > 200, "Missing review border"
        camera.press("menu", capture=False)
        camera.wait_until(lambda: not review_open(camera) and
                          completed_capture_photos(camera, inventory, previous, 0) is not None,
                          "DISCARD releases the held capture", seconds=15)


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough("Discard a captured photo from the scanner", role="test")
def discard_photo(camera, guide):
    review_photo(camera, guide, "DISCARD", 0)


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough("Save a captured photo from the scanner", role="test")
def save_photo(camera, guide):
    review_photo(camera, guide, "SAVE IMAGE", 1)


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough("Import a recipe from a captured photo", role="test")
def import_photo(camera, guide):
    review_photo(camera, guide, "ADD TO LIBRARY", 0, include_recipe=True)


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough("Review and remember a settings QR code", role="test")
def settings_qr(camera, guide):
    prepare(camera, guide)
    detect_when(camera, guide, 2, "CONTINUOUS")
    studio = {"screen": {"framing_guideline": "golden_ratio", "surround": "line",
                         "desqueeze": "1.33x", "desqueeze_jpeg": False},
              "metadata": {"name": "Studio"}}
    off = {"screen": {"framing_guideline": "off"}}
    fields = ("shape_guide", "shape_surround_view", "shape_desqueeze", "shape_desqueeze_jpeg")

    def screen_values():
        return tuple(camera.word(field) for field in fields)

    initial = screen_values()
    changed = (4, 2, 133, 0)
    only_guide_off = (0xffffffff, *changed[1:])
    assert all(before != after for before, after in zip(initial, changed, strict=True)), initial

    with guide.step("Inspect and approve a settings QR code"):
        set_scene(camera, studio, settings_id="studio")
        wait_review(camera, screenshot=True, expected=("GUIDE", "GOLDEN RATIO", "SURROUND VIEW",
                    "BLACK", "LINE", "DESQUEEZE", "1.33X", "DESQUEEZE JPEG", "ON", "OFF"))
        assert screen_values() == initial
        camera.press("down", capture=False)
        camera.press("menu", capture=False)
        camera.wait_until(lambda: screen_values() == changed and not review_open(camera),
                          "apply the four approved settings", seconds=15)

    with guide.step("Review changed settings even when a QR ID is reused"):
        set_scene(camera, off, settings_id="studio")
        wait_review(camera, expected=("GUIDE", "GOLDEN RATIO", "OFF"))
        assert screen_values() == changed
        camera.press("menu", capture=False)
        camera.wait_until(lambda: screen_values() == only_guide_off and not review_open(camera),
                          "clear only the framing guideline", seconds=15)

    with guide.step("Apply the previously approved settings QR again"):
        set_scene(camera, studio, settings_id="studio")
        camera.wait_until(lambda: screen_values() == changed,
                          "automatically reapply the approved settings", seconds=15)
        camera.wait_until(lambda: not review_open(camera), "dismiss the applied notice", seconds=5)
