"""Decode the QR visible on the emulated X70 LCD."""
from tools.walkthroughs.card_json import card_json
import base64
from io import BytesIO
from urllib.parse import urlsplit

from PIL import Image
import zxingcpp

from fujimod.walkthroughs import walkthrough

from decomp.mods.recipes.walkthroughs import _xpp
from decomp.mods.recipes.walkthroughs._fixtures import PROTECTED_CARD, filename
from decomp.mods.recipes.walkthroughs._helpers import back_to_root, choose_row, open_favorite, open_root, wait_card
from tools.walkthroughs.display import capture_display
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.menu_rows import menu_row
from tools.walkthroughs.text_entry import shown_texts


def unpack_heatshrink(payload):
    """Independent oracle for the fixed v1 heatshrink parameters."""
    bits = iter((byte >> shift) & 1 for byte in payload for shift in range(7, -1, -1))

    def field(width):
        value = 0
        for _ in range(width):
            value = value * 2 + next(bits)
        return value

    output = bytearray()
    while True:
        try:
            if field(1):
                output.append(field(8))
            else:
                offset = field(9) + 1
                length = field(4) + 1
                for _ in range(length):
                    output.append(output[-offset])
        except StopIteration:
            return output
        assert len(output) <= 2048


def white_edge(gray, x=None):
    if x is None:
        x = gray.width - 1
    edge = gray.crop((x, 0, x + 1, gray.height))
    return edge.point(lambda v: 255 if v == 255 else 0).getbbox()


def assert_full_height_fit(frame):
    """The rightmost white square reserves a quiet zone and uses the largest scale."""
    gray = frame.convert('L')
    bounds = white_edge(gray)
    assert bounds, 'No QR quiet zone touches the right edge of the LCD'
    _, top, _, bottom = bounds
    side = bottom - top
    assert top == (frame.height - side) // 2

    qr = gray.crop((frame.width - side, top, frame.width, bottom))
    dark = qr.point(lambda v: 255 if v < 128 else 0)
    x, y, right, bottom = dark.getbbox()
    scale, remainder = divmod(x, 4)
    assert scale > 0 and remainder == 0
    assert x == y == side - right == side - bottom == 4 * scale
    modules, remainder = divmod(side, scale)
    assert remainder == 0
    assert (scale + 1) * modules > min(frame.width, frame.height)


def show_qr(camera, slot):
    rows = camera.menu()['raw_items']
    key = next(row['value'] for i, row in enumerate(rows)
               if row.get('listed_index') is not None and menu_row(camera, i)['label'] == 'SHOW QR CODE')
    choose_row(camera, key)
    camera.press('menu')
    camera.wait_until(lambda: 'SHOW QR CODE' in shown_texts(camera, title=True),
                      'QR export page open', seconds=10)
    # page.c's export_stage: READY (3) and FAILED (4) are the terminal states.
    stage = camera.symbols['qr_export_stage']
    camera.wait_until(lambda: camera.word(stage) >= 3, 'QR export finished', seconds=20)
    assert camera.word(stage) == 3, 'QR export failed'

    frame = None

    def presented():
        nonlocal frame
        scanout = capture_display(camera)
        if scanout is None:
            return False
        frame = Image.open(BytesIO(scanout.png()))
        gray = frame.convert('L')
        bounds = white_edge(gray)
        if bounds is None:
            return False
        side = bounds[3] - bounds[1]
        # The paper can reach the right edge while the whole page is still
        # sliding in. Check the opposite paper edge before taking the frame.
        return (frame.height // 2 < side <= frame.width
                and white_edge(gray, frame.width - side) == bounds)

    try:
        camera.wait_until(presented, 'QR quiet zone presented on the LCD', seconds=10)
    finally:
        if frame is not None:
            frame.save(camera.output / f'recipe-qr-{slot}.png')
    assert frame is not None
    assert_full_height_fit(frame)
    return shared_recipe(camera, frame, slot)


def shared_recipe(camera, frame, slot):
    """The recipe in the QR code on the LCD, which must be favorite `slot`'s file."""
    code = zxingcpp.read_barcode(frame)
    assert code is not None, 'No QR was detected in the LCD capture'
    url = urlsplit(code.text)
    assert (url.scheme, url.netloc, url.path, url.query) == ('https', 'fujimod.com', '/recipe', '')
    assert url.fragment.startswith('?v1=')
    payload = url.fragment.removeprefix('?v1=')
    assert payload and '=' not in payload
    json_bytes = unpack_heatshrink(base64.urlsafe_b64decode(payload + '=' * (-len(payload) % 4)))
    saved = card_json(camera.card_file('FUJIMOD/CSETTING/' + filename(slot - 1)))
    assert card_json(json_bytes) == saved
    return saved


def show_qr_xpp(camera, guide, slot):
    """The X-Processor Pro page: a title over the code, so the code is not the LCD's full height."""
    _xpp.open_favorite(camera, guide, slot)
    _xpp.choose(camera, guide, 'SHOW QR CODE')
    # xpp/page.c's export_stage: READY (2) and FAILED (3) are the terminal states.
    camera.wait_until(lambda: camera.word('FM_RecipeQr_stage') in (2, 3), 'QR export finished', seconds=20)
    assert camera.word('FM_RecipeQr_stage') == 2, 'QR export failed'
    frame = None

    def readable():
        nonlocal frame
        frame = Image.open(BytesIO(camera.capture().png()))
        return zxingcpp.read_barcode(frame) is not None
    with guide.step('Scan the QR code on the LCD'):
        camera.wait_until(readable, 'the QR code on the LCD', seconds=10)
    frame.save(camera.output / f'recipe-qr-{slot}.png')
    saved = shared_recipe(camera, frame, slot)
    camera.press('back')
    camera.wait_until(lambda: camera.word('FM_RecipeQr_stage') == 0, 'the QR page closed', seconds=10)
    return saved


@card_files(PROTECTED_CARD)
@walkthrough('Share a custom setting as a QR code', feature='recipe_qr_export')
def recipe_qr(camera, guide):
    wait_card(camera, count=7)
    if _xpp.is_xpp(camera):
        _xpp.open_root(camera, guide)
        first = show_qr_xpp(camera, guide, 1)
        if 'UNSELECT' not in _xpp.labels(camera):
            camera.press('back')
        second = show_qr_xpp(camera, guide, 2)
        assert second['protected'] and second['name'] != first['name']
        return
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    with guide.step('Show and scan the selected recipe'):
        first = show_qr(camera, 1)
    back_to_root(camera)
    open_favorite(camera, guide, 2)
    with guide.step('Show and scan a different recipe'):
        second = show_qr(camera, 2)
        assert second['protected'] and second['name'] != first['name']
