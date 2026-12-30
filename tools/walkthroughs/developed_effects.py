"""Shared capture checks for effects on the developed plane (halation, film
grain) in every IMAGE QUALITY with RAW and every ASPECT RATIO.

Each check shoots the same scene with the effect OFF and then ON through
native input. The JPEGs are compared in the saved file's own geometry; the
RAF's sensor data (its CFA section) must be byte-identical between the two
shots. The scene is external sensor input; nothing here patches a plane or a
saved file.
"""
from hashlib import sha256
from io import BytesIO
import struct

import numpy as np
from PIL import Image

from tools.walkthroughs.target import stock_setting_row
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.input_settings import input_setting

SCENE_WIDTH, SCENE_HEIGHT = 4896, 3264
# Lamps (x, y, radius) on a dark field and a mid-gray field (x >= GRAY_X),
# placed inside the frame of every aspect ratio (17:6 keeps rows 768-2495,
# 1:1 columns 816-4079), so each crop sees every lamp and its ring.
LAMPS = ((1300, 1450, 25), (2000, 1700, 60), (1500, 2000, 12))
GRAY_X = 3000
# A flat patch of the dark field, inside every aspect's frame and beyond the
# glow of the lamps and of the gray field's edge (STRONG adds 0.0 there in
# the 3:2 run; the clipped gray field glows about 300 px into the dark). The
# scene exposes it near luma 34 and clips the gray field to 255, so the
# patch is where grain shows and the exposure control for both effects.
PATCH = (850, 800, 350, 250)     # x, y, width, height
# A flat patch of the gray field, inside every aspect's frame. The X-E2S 1.11
# exposes the scene darker: the dark patch at luma 1, the gray field at 149.
GRAY_PATCH = (3200, 800, 350, 250)
RING = (10, 200)                 # px outside a lamp's edge

# Largest OFF-to-ON change of the dark patch's mean luma that still counts
# as the same exposure. 16:9 pairs shift it by about 1.0 with either effect
# (-0.93 halation, -1.02 grain), other pairs by 0.1 or less; a shot exposed
# before AE settles is 3 levels or more off.
EXPOSURE_TOLERANCE = 2.0

def quality_row(camera):
    """IMAGE QUALITY on this camera, by the stock setting it opens."""
    return stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY', firmware=camera.catalog.firmware_id)


def image_size_row(camera):
    """IMAGE SIZE on this camera, by the stock setting it opens."""
    return stock_setting_row('ui_shooting_menu_node', 'UI_SETP_PIXEL', firmware=camera.catalog.firmware_id)
# Stock IMAGE SIZE values of the L aspects (X-E2S 1.11 menu: 1, 2, 3 then M, S).
NATIVE_ASPECTS = {'3:2': 1, '16:9': 2, '1:1': 3}
# IMAGE QUALITY choices with RAW: label, menu key, JPEG quality input
# (ui_input_settings quality: 1 FINE, 0 NORMAL).
RAW_QUALITIES = (('FINE+RAW', 2, 1), ('NORMAL+RAW', 3, 0), ('ULTRAFINE+RAW', 7, 1))
ASPECT_INDEX = {aspect.label: index for index, aspect in enumerate(ASPECTS)}


def lamp_scene(camera, guide):
    rgb = np.full((SCENE_HEIGHT, SCENE_WIDTH, 3), 8, np.uint8)
    rgb[:, GRAY_X:] = 110
    yy, xx = np.mgrid[0:SCENE_HEIGHT, 0:SCENE_WIDTH]
    for x, y, r in LAMPS:
        rgb[np.hypot(xx - x, yy - y) <= r] = 255
    data = rgb.tobytes()
    with guide.fixture('A lamp scene: three lamps on a dark field beside a gray field'):
        camera.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, data)
    guide.report['lamp_scene'] = dict(width=SCENE_WIDTH, height=SCENE_HEIGHT, lamps=LAMPS, gray_x=GRAY_X,
                                      sha256=sha256(data).hexdigest())


def choose_quality(camera, guide, label, key, jpeg_quality, *, raw_format=2):
    quality = quality_row(camera)
    with guide.step(t'Choose {quality.path()}'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step(f'Choose {label}'):
        select_choice(camera, key)
    camera.press('menu')
    assert (input_setting(camera, 'quality'), input_setting(camera, 'ccd_raw')) == (jpeg_quality, raw_format), label


def choose_aspect(camera, guide, label):
    apply_menu_choice(camera, guide, 'shape_aspect_item', ASPECT_INDEX[label], label)
    assert camera.word('shape_aspect_ratio') == ASPECTS[ASPECT_INDEX[label]].code, label


def choose_native_aspect(camera, guide, label):
    size = image_size_row(camera)
    with guide.step(t'Choose {size.path()}'):
        camera.select_menu_item(size)
    camera.open_menu_item(size)
    with guide.step(f'Choose L {label}'):
        select_choice(camera, NATIVE_ASPECTS[label])
    camera.press('menu')


def prepare(camera, guide):
    """MF and the lamp scene; live view levels the exposure off after the
    scene change (the first shot after it is exposed before AE settles)."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    lamp_scene(camera, guide)
    camera.return_to_shooting()
    settle_exposure(camera)


def planes(camera, photo, size):
    """A saved JPEG's stored Y, Cb, Cr. Decoding through RGB would clip the
    colors a film renders outside sRGB and move their luma and chroma."""
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        assert image.size == size, (image.size, size)
        image.draft('YCbCr', image.size)
        assert image.mode == 'YCbCr', image.mode
        return np.asarray(image, dtype=float)


def offset(size):
    """The saved frame's origin in scene pixels: a centered crop."""
    return (SCENE_WIDTH - size[0]) // 2, (SCENE_HEIGHT - size[1]) // 2


def rings(values, size):
    """Mean Y, Cb, Cr in the ring around each lamp."""
    left, top = offset(size)
    yy, xx = np.mgrid[0:size[1], 0:size[0]]
    out = []
    for x, y, r in LAMPS:
        d = np.hypot(xx - (x - left), yy - (y - top)) - r
        out.append(values[(d > RING[0]) & (d <= RING[1])].mean(axis=0))
    return np.array(out)


def flat_patch(values, size, patch=PATCH):
    left, top = offset(size)
    x, y, w, h = patch
    return values[y - top:y - top + h, x - left:x - left + w, 0]


# The CFA section opens with a little-endian TIFF whose 0xf000 sub-IFD
# describes the sensor data. Two of its entries are not sensor data: the white
# balance G, R, B levels, 0xf00d (auto; exiftool WB_GRBLevelsAuto) and 0xf00e
# (as shot; WB_GRBLevels). capture_build_preview_parameters (0x011dce9c) copies them from
# the capture stage's AWB triplets, state +0xac0..0xac4 and +0x2570..0x2574
# (written by processing_capture_settings.c from the capture profile), and
# raf_write_directory serializes them at
# raw+584..595 and raw+596..607 in an X70 1.10 RAF. Auto white balance follows
# the live view until the shutter, so the levels of two shots of the same
# scene can differ by one step (blue 0x1be/0x1bd at raw+592 and raw+604) while
# every sensor byte is identical; the CFA comparison leaves out exactly these
# two entries and reports them separately.
WHITE_BALANCE_TAGS = {0xf00d: 'white_balance_auto', 0xf00e: 'white_balance'}


def cfa_white_balance(raw):
    """{tag: (offset, (G, R, B))} for the CFA section's white balance levels."""
    assert raw[:4] == b'II*\x00', raw[:4]
    ifd, = struct.unpack_from('<I', raw, 4)
    count, = struct.unpack_from('<H', raw, ifd)
    entries = [struct.unpack_from('<HHII', raw, ifd + 2 + 12 * i) for i in range(count)]
    sub = [value for tag, kind, n, value in entries if tag == 0xf000]
    assert len(sub) == 1, entries
    count, = struct.unpack_from('<H', raw, sub[0])
    found = {}
    for i in range(count):
        tag, kind, n, offset = struct.unpack_from('<HHII', raw, sub[0] + 2 + 12 * i)
        if tag in WHITE_BALANCE_TAGS:
            assert (kind, n) == (4, 3), (hex(tag), kind, n)
            found[tag] = (offset, struct.unpack_from('<3I', raw, offset))
    assert set(found) == set(WHITE_BALANCE_TAGS), found
    return found


def cfa_digest(raw):
    """SHA-256 of the CFA section with only the white balance levels zeroed,
    and those levels by name."""
    levels = cfa_white_balance(raw)
    masked = bytearray(raw)
    for offset, _ in levels.values():
        masked[offset:offset + 12] = bytes(12)
    return sha256(masked).hexdigest(), {WHITE_BALANCE_TAGS[tag]: values for tag, (_, values) in levels.items()}


def raf_sections(camera, photo):
    """SHA-256 of the RAF's preview JPEG, metadata and CFA sections (the CFA
    digest leaves out the white balance levels, reported as `white_balance`)."""
    path = photo['path'][:-4] + '.RAF'
    payload = camera.card_file(path)
    assert payload.startswith(b'FUJIFILMCCD-RAW '), path
    preview, preview_size, tags, tags_size, raw, raw_size = struct.unpack_from('>6I', payload, 84)
    assert raw + raw_size == len(payload), path
    digest = lambda start, size: sha256(payload[start:start + size]).hexdigest()
    raw_digest, white_balance = cfa_digest(payload[raw:raw + raw_size])
    return dict(path=path, bytes=len(payload), preview=digest(preview, preview_size),
                tags=digest(tags, tags_size), raw=raw_digest, white_balance=white_balance)


# Virtual seconds in REC before each compared shot, so auto exposure has
# leveled off after the menu visit: without it, the ON shot of a
# ULTRAFINE+RAW pair had CFA values about 1.5 % lower than the OFF shot's
# and a 16:9 pair's dark patch read 1.0 level darker.
SETTLE_SECONDS = 3


def settle_exposure(camera, seconds=SETTLE_SECONDS):
    from emulator.viewer.x70_110.walkthrough import TICKS_PER_SECOND
    target = camera.board.virtual_ticks + seconds * getattr(camera, 'ticks_per_second', TICKS_PER_SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'REC auto exposure settling',
                      seconds=seconds + 1, until_tick=target)


def _jpeg_of(camera, photo):
    """The capture's JPEG. With RAW, the newest file can be the RAF when the
    JPEG's write ends later (65:24 FINE+RAW with grain): wait, bounded, for
    the JPEG of the same capture."""
    from tools.emulator.prepare.card import CardBusy, InvalidFile
    path = photo['path'][:-4] + '.JPG'

    def ready():
        try:
            return camera.card_file(path)[:2] == b'\xff\xd8'
        except (CardBusy, InvalidFile, FileNotFoundError):
            return False
    camera.wait_until(ready, f'the JPEG {path}', seconds=15)
    return dict(photo, path=path)


def shoot_pair(camera, guide, *, effect, choose_off, choose_on, raw, size, settle=settle_exposure):
    """OFF then ON shots of the lamp scene, each after choosing its value in
    the menu: a menu visit before a shot changes the exposure of a cropped
    aspect (the dark patch read 3 levels brighter after one than before it,
    17:6, 2.35:1 and 5:4 runs). Returns both JPEGs' planes and, with RAW, the
    RAFs' sections."""
    shots = {}
    for state, choose in (('OFF', choose_off), ('ON', choose_on)):
        choose()
        camera.return_to_shooting()
        settle(camera)
        photo = _jpeg_of(camera, camera.take_photo())
        with guide.step(f'View the photograph with {effect} {state}'):
            shots[state] = dict(photo=photo, planes=planes(camera, photo, size))
            (guide.output / f'{state.lower()}.jpg').write_bytes(camera.card_file(photo['path']))
            if raw:
                shots[state]['raf'] = raf_sections(camera, photo)
                (guide.output / f'{state.lower()}.raf').write_bytes(camera.card_file(photo['path'][:-4] + '.RAF'))
    if raw:
        off, on = shots['OFF']['raf'], shots['ON']['raf']
        guide.report.setdefault('raf', []).append(dict(off=off, on=on))
        assert off['raw'] == on['raw'], ('the RAF sensor data is unchanged', off, on)
    return shots
