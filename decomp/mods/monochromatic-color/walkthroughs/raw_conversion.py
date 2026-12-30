"""RAW CONVERSION > MONOCHROME WC and MONOCHROME MG: they open with the values the RAF was
shot with, and every value, chosen through native input, develops the converted JPEG with
that tint and is recorded in its MakerNote."""
from io import BytesIO
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.photos import saved_photos
from tools.walkthroughs.text_entry import drawn_texts

from .toning import ALL_FILMS, MONOCHROME, STEPS, _film, _gray_scene, _mean_rgb, label

# PLAYBACK MENU's RAW CONVERSION row and this mod's rows (monochromatic_color.c).
MAKER_SETTING = 0x1f02
SHOT = (3, 0)                                    # WARM-COOL, MAGENTA-GREEN of the RAF
ROWS = {
    'warm_cool': ('monochromatic_raw_warm_cool', 'MONOCHROME WC', lambda rgb: rgb[0] - rgb[2]),
    'magenta_green': ('monochromatic_raw_magenta_green', 'MONOCHROME MG',
                      lambda rgb: rgb[1] - (rgb[0] + rgb[2]) / 2),
}


def _key(camera, symbol):
    """The key the build gave a row: a declared row's key is the projection's,
    1 and 2 inside a page, so it is read from the built menu, not assumed."""
    name = f'{symbol}_item'
    return next(item['key'] for item in camera.inventory.items.values() if item['name'] == name)


def _setting(payload):
    """FujiMod's MONOCHROMATIC COLOR MakerNote value as (WC, MG), or None."""
    from PIL import Image
    with Image.open(BytesIO(payload)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'no native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    count = struct.unpack_from('<H', maker, offset)[0]
    for i in range(count):
        tag, kind, _, value = struct.unpack_from('<HHII', maker, offset + 2 + i * 12)
        if tag == MAKER_SETTING and kind == 3:
            return (value & 0xff) - 9, (value >> 8 & 0xff) - 9
    return None


def _paged(camera):
    """FM_MONOCHROMATIC_COLOR_RAW_PAGE: one MONOCHROMATIC COLOR row opening WARM-COOL and MAGENTA-GREEN."""
    return 'monochromatic_raw_item' in camera.symbols


def _open_row(camera, guide, symbol, name):
    """From playback, or from the RAW CONVERSION list a previous choice returned to."""
    node = camera.symbols['ui_raw_conversion_node']
    if camera.menu()['pointer'] != node:
        camera.press('menu', navigation=True)
        with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
            # The row whose child is RAW CONVERSION: its key is per body (X70 0xac, X100T 0xb0).
            camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == node, 20)
        camera.press('right', navigation=True)
    if _paged(camera):
        page = _key(camera, 'monochromatic_raw')
        with guide.step('Choose MONOCHROMATIC COLOR'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == page, 20)
        camera.press('right', navigation=True)
    key = _key(camera, symbol)
    with guide.step(f'Choose {name}'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == key, 20)


def _raw_choice(camera, guide, symbol, name, value):
    _open_row(camera, guide, symbol, name)
    camera.press('right')
    with guide.step(f'Choose {label(value)}'):
        select_choice(camera, value + 9)
    camera.press('menu', navigation=True)        # MENU/OK commits and returns to its list
    # The X100T closes the value popup a few frames after the press.
    returned = (lambda: camera.menu()['screen_kind'] == 'list') if _paged(camera) else (
        lambda: camera.menu()['pointer'] == camera.symbols['ui_raw_conversion_node'])
    camera.wait_until(returned, 'the list after the choice', seconds=5)
    menu = camera.menu()
    if _paged(camera):
        # Back on the MONOCHROMATIC COLOR page (lib/menu card pages reopen on
        # their first row); BACK returns to RAW CONVERSION on MONOCHROMATIC COLOR.
        rows = sorted(_key(camera, row) for row in
                      ('monochromatic_raw_warm_cool', 'monochromatic_raw_magenta_green'))
        assert sorted(row['value'] for row in menu['raw_items']) == rows, menu
        camera.press('back', navigation=True)
        menu = camera.menu()
        key = _key(camera, 'monochromatic_raw')
    else:
        key = _key(camera, symbol)
    assert menu['pointer'] == camera.symbols['ui_raw_conversion_node'] and menu['selected_item']['value'] == key, menu


@ALL_FILMS
@still_capture_inputs
@walkthrough('Shoot a MONOCHROME RAW photograph with WARM-COOL +3')
def raw_monochrome_ready(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _gray_scene(camera, guide)
    _film(camera, guide, MONOCHROME)
    apply_menu_choice(camera, guide, 'monochromatic_warm_cool_item', SHOT[0] + 9, label(SHOT[0]))
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.return_to_shooting()
    photo = camera.take_photo()
    shown = camera.enter_playback(photo)
    with guide.step('View the RAW photograph in playback'):
        assert shown['path'] == photo['path']
        assert _setting(camera.card_file(photo['path'])) == SHOT


@still_capture_inputs
@walkthrough('Open RAW CONVERSION with the toning the photograph was shot with', start_from=raw_monochrome_ready)
def raw_as_shot(camera, guide):
    _open_row(camera, guide, ROWS['warm_cool'][0], ROWS['warm_cool'][1])
    with guide.step('View MONOCHROME WC +3 and MONOCHROME MG 0 as shot'):
        signed = lambda name: (camera.word(camera.symbols[name]) + (1 << 31)) % (1 << 32) - (1 << 31)
        assert (signed('monochromatic_raw_warm_cool'), signed('monochromatic_raw_magenta_green')) == SHOT


def _convert(camera, guide, name, value, expected, tint):
    before = set(saved_photos(camera.board, strict=True))
    camera.press('q')
    with guide.step('Press Q to create the JPEG'):
        camera.wait_until(lambda: any('STORE' in text for text in drawn_texts(camera)),
                          'RAW CONVERSION preview', seconds=30)
    camera.press('menu')
    camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                      'converted JPEG on drained SD media', seconds=30)
    path, = set(saved_photos(camera.board, strict=True)) - before
    with guide.step(f'View the conversion with {name} {label(value)}'):
        payload = camera.card_file(path)
        rgb = _mean_rgb(camera, dict(path=path))
        measured = float(tint(rgb))
        guide.report['conversion'] = dict(path=path, rgb=[round(float(c), 2) for c in rgb], tint=round(measured, 2))
        assert _setting(payload) == expected, _setting(payload)
        # The tested axis's tint follows its sign; the other axis's (WC +3 under
        # MG) adds under one level to the MG measure.
        if value:
            assert measured * value > 1.0, (value, rgb)
        else:
            assert abs(measured) <= 1.5, rgb


def _value_guide(key, value):
    symbol, name, tint = ROWS[key]
    shot = SHOT[0] if key == 'warm_cool' else SHOT[1]

    @still_capture_inputs
    @walkthrough(f'Convert a RAW photograph with {name} {label(value)}', start_from=raw_monochrome_ready)
    def converted(camera, guide):
        # A choice commits only when it changes the value: step off the as-shot one first.
        if value == shot:
            _raw_choice(camera, guide, symbol, name, value - 1)
        _raw_choice(camera, guide, symbol, name, value)

        def verify(camera, guide):
            expected = (value, SHOT[1]) if key == 'warm_cool' else (SHOT[0], value)
            _convert(camera, guide, name, value, expected, tint)
        camera.verify_option(f'{symbol}_item', value + 9, verify)
    converted.walkthrough_factory = True
    return converted


for _row in ROWS:
    for _value in STEPS:
        globals()[f'raw_{_row}_{"m" if _value < 0 else "p"}{abs(_value)}'] = _value_guide(_row, _value)
del _row, _value
