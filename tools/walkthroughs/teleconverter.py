"""DIGITAL FOCAL LENGTH (the stock digital teleconverter) through native input, for guides that check the saved
picture at 28, 35 and 50 mm. At 35 and 50 mm the encoder keeps a centered 3920 x 2612 or 2744 x 1828 window of the
4896 x 3264 plane and scales it to the IMAGE SIZE."""
from fujimod.walkthroughs import ref
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.target import stock_menus, firmware_id, stock_setting_row

FOCAL_LENGTH = ref(menu='ui_shooting_menu_node', key=0x6b)
FOCAL_LENGTHS = ('28mm', '35mm', '50mm')
# The window's share of the plane's width (raw-teleconverter's capture check), and its Q12 zoom.
CROP = {'28mm': 1.0, '35mm': 3920/4896, '50mm': 2744/4896}
# The L picture at 3:2 with DIGITAL TELE-CONV. upscaling off (the default): the crop saved at its own size.
NATIVE_SIZE = {'35mm': (3920, 2608), '50mm': (2736, 1824)}
ZOOM_STEP, ZOOM_ON = 0x688, 0x67c          # ui_input_settings fields


def offered():
    """Whether the target's stock SHOOTING MENU has DIGITAL FOCAL LENGTH (28, 35, 50 mm) at FOCAL_LENGTH; guides that
    need it exist only then. The X30's row for the same setting (0x6e) is INTELLIGENT DIGITAL ZOOM ON/OFF: the X30
    has a 28-112 mm optical zoom and only a 2.0x intelligent digital zoom, no 28/35/50 mm digital teleconverter
    (FUJIFILM X30 Owner's Manual, Shooting Menu > INTELLIGENT DIGITAL ZOOM,
    https://fujifilm-dsc.com/en/manual/x30/menu_shooting/intelligent_digital_zoom/index.html)."""
    try:
        row = stock_setting_row(FOCAL_LENGTH.menu, 'UI_SETP_SUPER_RESOLUTION_ZOOM_STEP')
    except ValueError:  # the body lists no such setting exactly once
        return False
    if row != FOCAL_LENGTH:
        return False
    menus = stock_menus(firmware_id())
    row = menus.row(menus.pointer(FOCAL_LENGTH.menu), FOCAL_LENGTH.key)
    return sorted(child['key'] for child in menus.nodes[row['child']]['rows']) == list(range(len(FOCAL_LENGTHS)))


def applied(camera, index):
    settings = camera.symbols['ui_input_settings']
    return camera.word(settings + ZOOM_STEP) == index and camera.word(settings + ZOOM_ON) == int(index != 0)


def choose_focal_length(camera, guide, index):
    """Choose 28mm, 35mm or 50mm (index 0..2) and wait until it applies; nothing when it already has."""
    if applied(camera, index):
        return
    camera.return_to_shooting()
    with guide.step('Choose SHOOTING MENU > DIGITAL FOCAL LENGTH'):
        camera.select_menu_item(FOCAL_LENGTH)
    camera.open_menu_item(FOCAL_LENGTH)
    with guide.step(f'Choose {FOCAL_LENGTHS[index]}'):
        select_choice(camera, index)
    camera.press('menu')
    camera.return_to_shooting()
    camera.wait_until(lambda: applied(camera, index), f'{FOCAL_LENGTHS[index]} applied', seconds=5)


def luma_of(camera, photo):
    from io import BytesIO
    import numpy as np
    from PIL import Image
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        return np.asarray(image.convert('L'), dtype=float)


def effect_pairs(camera, guide, other, effect, choose_off, choose_on, ready=lambda: True, scene=None):
    """The effect's ON and OFF luma at 28 mm and at focal length `other` (1 or 2), as a dict
    {focal: (on, off)}. The effect starts ON (a card fixture); exposure is the caller's (manual, so the pair
    differs only by the effect). Order: 28 mm ON, OFF; `other` OFF, ON: two effect changes, one focal change.
    `scene(index)`, when given, is the sensor picture (H x W x 3 uint8) for focal length `index`: a test that wants
    the same saved picture at every focal length shrinks its subject by CROP."""
    def show(index):
        if scene is not None:
            with guide.fixture(f'The picture for {FOCAL_LENGTHS[index]}'):
                camera.set_scene_rgb(4896, 3264, scene(index).tobytes())
    shots = {}

    def shoot(label):
        camera.return_to_shooting()
        camera.wait_until(ready, f'{effect} ready', seconds=10)
        photo = camera.take_photo()
        with guide.step(f'View the {effect} {label} photograph'):
            return luma_of(camera, photo)
    show(0)
    choose_focal_length(camera, guide, 0)
    on = shoot('ON at 28mm')
    choose_off()
    shots['28mm'] = (on, shoot('OFF at 28mm'))
    show(other)
    choose_focal_length(camera, guide, other)
    off = shoot(f'OFF at {FOCAL_LENGTHS[other]}')
    choose_on()
    shots[FOCAL_LENGTHS[other]] = (shoot(f'ON at {FOCAL_LENGTHS[other]}'), off)
    return shots
