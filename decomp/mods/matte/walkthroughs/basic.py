"""MATTE on the saved JPEG: the page in Focalized UI's IMAGE QUALITY section,
every border size and color, the output ratio, persistence, and the photograph
it must leave unchanged. Each shot is checked against the same scene without a
matte: the same content at the same pixels, inside a larger canvas, and the
selected color beyond it."""
from io import BytesIO
import struct
from time import perf_counter

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.developed_effects import choose_aspect
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import (ASPECTS, DESQUEEZES, apply_menu_choice,
                                                 assert_playback, manual_focus)
from tools.walkthroughs.teleconverter import choose_focal_length
from tools.walkthroughs import saved_settings

PAGE = 'matte'
ENABLED = 'matte_enabled'
COLOR = 'matte_color'
BORDER = 'matte_border'
SHRINK = 'matte_shrink'
RATIO = 'matte_ratio'
COLORS = ('WHITE', 'BLACK', '50% GRAY')
BORDERS = ('8 PX', '64 PX', '128 PX', '5%', '10%', '25%')
# The default enabled catalog sorted by proportion: 17:6, 65:24, 47:20,
# 16:9, 3:2, 4:3, 5:4, 7:6, 1:1. The two optional wide ratios stay
# disabled. Option 0 is OFF, so 16:9 is the fourth ratio, at option 4.
RATIO_16_9 = 4
RGB = {'WHITE': (255, 255, 255), 'BLACK': (0, 0, 0), '50% GRAY': (128, 128, 128)}
SCENE = (4896, 3264)
SOURCE = (4896, 3264)
STORED_COLOR = {'WHITE': 'white', 'BLACK': 'black', '50% GRAY': 'gray_50'}
STORED_BORDER = {'8 PX': '8_px', '64 PX': '64_px', '128 PX': '128_px',
                 '5%': '5_percent', '10%': '10_percent', '25%': '25_percent'}
MATTE_BORDER_5_PERCENT = 1005
MATTE_BORDER_10_PERCENT = 1010
MATTE_BORDER_25_PERCENT = 1025


def _expected_border(label, source=SOURCE):
    """The border size MATTE draws on this side, in output pixels (whole
    percent of the larger source side, rounded up)."""
    if label.endswith('PX'):
        return int(label.split()[0])
    percent = int(label.rstrip('%'))
    return (max(source) * percent + 99) // 100


def _expected_canvas(label, ratio=(0, 0), source=SOURCE):
    border = _expected_border(label, source)
    width = (source[0] + 2 * border + 15) // 16 * 16
    height = (source[1] + 2 * border + 7) // 8 * 8
    if ratio[0] and ratio[1]:
        if width * ratio[1] < height * ratio[0]:
            width = (height * ratio[0] + ratio[1] - 1) // ratio[1]
            width = (width + 15) // 16 * 16
        else:
            height = (width * ratio[1] + ratio[0] - 1) // ratio[0]
            height = (height + 7) // 8 * 8
    return width, height


SCALE = 65536
ENVELOPE = 9600 * 2160


def _align(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def _scaled(value, scale, alignment):
    value = (value * scale + SCALE - 1) // SCALE
    return _align(max(value, 1), alignment)


def _scaled_canvas(label, ratio, source, fit):
    """The host geometry's shrink: one Q16 scale of the photograph and all
    four borders, with the canvas aligned outward."""
    border = _expected_border(label, source)
    width = _align(source[0] + 2 * border, 16)
    height = _align(source[1] + 2 * border, 8)
    if ratio[0] and ratio[1]:
        if width * ratio[1] < height * ratio[0]:
            width = _align((height * ratio[0] + ratio[1] - 1) // ratio[1], 16)
        else:
            height = _align((width * ratio[1] + ratio[0] - 1) // ratio[0], 8)
    left, top = (width - source[0]) // 2, (height - source[1]) // 2
    sides = (left, width - source[0] - left, top, height - source[1] - top)
    fit = min(fit, ENVELOPE)
    if width * height <= fit:
        return width, height, left, top, source[0], source[1]

    def layout(scale):
        content = (_scaled(source[0], scale, 16), _scaled(source[1], scale, 8))
        canvas = (_align(content[0] + (sides[0] * scale + SCALE - 1) // SCALE +
                         (sides[1] * scale + SCALE - 1) // SCALE, 16),
                  _align(content[1] + (sides[2] * scale + SCALE - 1) // SCALE +
                         (sides[3] * scale + SCALE - 1) // SCALE, 8))
        return canvas[0], canvas[1], content[0], content[1]

    low, high, best = 1, SCALE - 1, 0
    while low <= high:
        middle = (low + high) // 2
        w, h, _, _ = layout(middle)
        if w * h <= fit:
            best, low = middle, middle + 1
        else:
            high = middle - 1
    assert best, (label, source, fit)
    while best < SCALE - 1:
        w, h, _, _ = layout(best + 1)
        if w * h > fit:
            break
        best += 1
    width, height, content_width, content_height = layout(best)
    return (width, height, (width - content_width) // 2, (height - content_height) // 2,
            content_width, content_height)


def _scene(camera, guide):
    """A light field with a dark cross whose position identifies every
    photograph pixel, so the inset can be compared without resampling."""
    rgb = np.full((SCENE[1], SCENE[0], 3), 140, np.uint8)
    rgb[1200:1260, 600:4300] = 35
    rgb[300:2900, 2400:2460] = 35
    with guide.fixture('A flat field with a dark cross'):
        camera.set_scene_rgb(SCENE[0], SCENE[1], rgb.tobytes())


@still_capture_inputs
@walkthrough('Show MATTE in Focalized UI', role='test', feature='matte')
def matte_page(camera, guide):
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    _scene(camera, guide)
    camera.return_to_shooting()
    page = ref(menu=PAGE)
    with guide.step(t'Find {page.path()} in IMAGE QUALITY'):
        camera.select_menu_item(page)
    camera.open_menu_item(page)
    for item in (ENABLED, COLOR, BORDER, SHRINK, RATIO):
        row = ref(menu=item)
        with guide.step(t'Choose {row}'):
            camera.select_menu_item(row)
    camera.press('back')
    camera.return_to_shooting()


def _shot(camera, guide, label):
    camera.return_to_shooting()
    before = (camera.board.instructions, camera.board.virtual_ticks)
    started = perf_counter()
    photo = camera.take_photo()
    seconds = perf_counter() - started
    after = (camera.board.instructions, camera.board.virtual_ticks)
    state = _matte_state(camera)
    with guide.step(label):
        jpeg = camera.card_file(photo['path'])
        with Image.open(BytesIO(jpeg)) as image:
            assert image.size == tuple(photo['dimensions']), (
                image.size, photo['dimensions'], _matte_state(camera))
            assert _exif_dimensions(jpeg) == image.size, (
                _exif_dimensions(jpeg), image.size)
            pixels = np.asarray(image.convert('RGB')).copy()
    return dict(photo=photo, jpeg=jpeg, pixels=pixels, state=state,
                timing=dict(seconds=round(seconds, 4),
                            instructions=after[0] - before[0],
                            ticks=after[1] - before[1]))


def _matte_state(camera):
    return {name: camera.word('Matte_' + name) for name in
            ('enabled', 'borderSetting', 'colorSetting', 'shrinkSetting', 'shots', 'lastStatus',
             'lastWidth', 'lastHeight',
             'composeCalls', 'skipStatus')}


def _exif_dimensions(jpeg):
    """ExifImageWidth/ExifImageHeight from the saved JPEG's APP1 TIFF."""
    at = 2
    while at + 4 <= len(jpeg) and jpeg[at] == 0xff and jpeg[at + 1] not in (0xda, 0xd9):
        size = int.from_bytes(jpeg[at + 2:at + 4], 'big')
        if size < 2:
            break
        data = jpeg[at + 4:at + 2 + size]
        if jpeg[at + 1] == 0xe1 and data.startswith(b'Exif\0\0'):
            tiff = data[6:]
            assert tiff[:4] == b'II*\0', tiff[:4]
            def entry(ifd, tag):
                count = struct.unpack_from('<H', tiff, ifd)[0]
                for index in range(count):
                    row = ifd + 2 + index * 12
                    if struct.unpack_from('<H', tiff, row)[0] == tag:
                        kind, number = struct.unpack_from('<HI', tiff, row + 2)
                        return kind, number, row + 8
                return None
            exif = entry(struct.unpack_from('<I', tiff, 4)[0], 0x8769)
            assert exif is not None, 'Exif IFD is missing'
            exif_ifd = struct.unpack_from('<I', tiff, exif[2])[0]
            values = []
            for tag in (0xa002, 0xa003):
                found = entry(exif_ifd, tag)
                assert found is not None and found[0] == 4 and found[1] == 1, (tag, found)
                values.append(struct.unpack_from('<I', tiff, found[2])[0])
            return tuple(values)
        at += 2 + size
    return None


def _check_matte(shot, color, border, *, ratio=None, source=SOURCE, shrink=False):
    pixels = shot['pixels']
    height, width = pixels.shape[:2]
    if shrink:
        expected_width, expected_height, left, top, content_width, content_height = \
            _scaled_canvas(border, ratio or (0, 0), source, source[0] * source[1])
    else:
        expected_width, expected_height = _expected_canvas(border, ratio or (0, 0), source)
        left, top = (expected_width - source[0]) // 2, (expected_height - source[1]) // 2
        content_width, content_height = source
    assert (width, height) == (expected_width, expected_height), \
        ((width, height), (expected_width, expected_height), shot['state'])
    want = RGB[color]
    ring = 12
    for part, rows, columns in (
            ('top', slice(0, max(top - ring, 1)), slice(None)),
            ('bottom', slice(height - max(height - top - content_height - ring, 1), height), slice(None)),
            ('left', slice(None), slice(0, max(left - ring, 1))),
            ('right', slice(None), slice(width - max(width - left - content_width - ring, 1), width))):
        if rows == slice(0, 1) or columns == slice(0, 1):
            continue
        patch = pixels[rows, columns]
        assert patch.size, (part, patch.shape)
        mean = patch.reshape(-1, 3).mean(axis=0)
        assert np.all(np.abs(mean - want) <= 4), (part, mean, want)
    return dict(width=width, height=height, left=left, top=top,
                content_width=content_width, content_height=content_height)


def _check_inset(shot, plain, geometry, source=SOURCE):
    """The photograph's content sits at the inset, unchanged: compare away
    from the JPEG's edge ringing and its 4:2:0 chroma pairs. A composed
    canvas selects a larger quality row than the plain shaped shot, which can
    shift the inset's levels by a count; remove that common offset."""
    left, top = geometry['left'], geometry['top']
    assert plain['pixels'].shape[:2] == source[::-1], (plain['pixels'].shape, source)
    inset = shot['pixels'][top:top + source[1], left:left + source[0], 0].astype(float)
    photograph = plain['pixels'][:, :, 0].astype(float)
    margin = 16
    difference = inset[margin:-margin, margin:-margin] - photograph[margin:-margin, margin:-margin]
    difference -= difference.mean()
    assert np.abs(difference).mean() < 1.5, (
        'inset content', np.abs(difference).mean(), np.abs(difference).max())


@walkthrough('Record a 5% white matte', start_from=matte_page, role='hero', feature='matte',
             hero=ref(menu=PAGE))
def white_matte(camera, guide):
    plain = _shot(camera, guide, 'View the photograph without a matte')
    assert plain['pixels'].shape[:2] == SOURCE[::-1], plain['pixels'].shape
    apply_menu_choice(camera, guide, ENABLED, 1, 'ON')
    shot = _shot(camera, guide, 'View the photograph with a 5% white matte')
    geometry = _check_matte(shot, 'WHITE', '5%')
    _check_inset(shot, plain, geometry)
    with guide.step('View the matte in playback'):
        camera.enter_playback(shot['photo'])
        assert_playback(camera, shot['photo'], (geometry['width'], geometry['height']))
    # PLAY toggles stock playback; BACK only steps through its info pages.
    camera.press('play')
    camera.return_to_shooting()
    assert camera.word('Matte_shots') >= 1
    assert (camera.word('Matte_lastWidth'), camera.word('Matte_lastHeight')) == \
        (geometry['width'], geometry['height'])
    camera.wait_until(lambda: _saved(camera, enabled='on'), 'MATTE ON saved', seconds=10)


def _saved(camera, **expected):
    section = saved_settings.section(camera, 'matte', {})
    if section is None:
        return False
    defaults = dict(enabled='off', color='white', border='5_percent', shrink='off', ratio=dict(width=0, height=0))
    return {**defaults, **section} == {**defaults, **expected}


def _one_color(camera, guide, index, label):
    apply_menu_choice(camera, guide, COLOR, index, label)
    shot = _shot(camera, guide, f'View the photograph with a {label} matte')
    _check_matte(shot, label, '5%')
    camera.wait_until(lambda: _saved(camera, enabled='on', color=STORED_COLOR[label]),
                      f'MATTE COLOR {label} saved', seconds=10)


@walkthrough('Choose the matte color', start_from=white_matte, role='hero', feature='matte',
             hero=ref(menu=COLOR))
def matte_color(camera, guide):
    _one_color(camera, guide, 1, 'BLACK')
    _one_color(camera, guide, 2, '50% GRAY')
    _one_color(camera, guide, 0, 'WHITE')


def _one_border(camera, guide, key, label):
    apply_menu_choice(camera, guide, BORDER, key, label)
    shot = _shot(camera, guide, f'View the photograph with a {label} border')
    _check_matte(shot, 'WHITE', label, shrink=True)
    assert shot['state']['shrinkSetting'] == 1, shot['state']
    assert shot['state']['lastStatus'] == 0, shot['state']
    camera.wait_until(lambda: _saved(camera, enabled='on', border=STORED_BORDER[label], shrink='on'),
                      f'BORDER SIZE {label} saved', seconds=10)


def _border_statuses(camera, guide):
    """Open BORDER SIZE, read each option's allowed state, and keep 5%."""
    row = ref(menu=BORDER)
    with guide.step(t'View {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    menu = camera.menu()
    statuses = dict(zip((item['value'] for item in menu['raw_items']),
                        menu['item_statuses']))
    camera.press('menu')
    from tools.walkthroughs.framing.outcomes import wait_for_choice_close
    wait_for_choice_close(camera)
    return statuses


@walkthrough('Choose the matte border size', start_from=matte_color, role='hero', feature='matte',
             hero=ref(menu=BORDER))
def matte_border(camera, guide):
    # With SHRINK TO FIT OFF, the 10% and 25% canvas exceeds the stock
    # panorama's 9600x2160 encoder class and is shown grayed.
    statuses = _border_statuses(camera, guide)
    assert statuses[MATTE_BORDER_10_PERCENT] == 2, statuses
    assert statuses[MATTE_BORDER_25_PERCENT] == 2, statuses
    assert statuses[MATTE_BORDER_5_PERCENT] == 0, statuses
    apply_menu_choice(camera, guide, SHRINK, 1, 'ON')
    statuses = _border_statuses(camera, guide)
    assert all(status == 0 for status in statuses.values()), statuses
    # Every size now shrinks the photograph into the shot's own pixel count,
    # so each one saves. Options are keyed by their stored border value. The
    # default is selected last.
    for key, label in ((MATTE_BORDER_25_PERCENT, '25%'), (64, '64 PX'),
                       (128, '128 PX'), (8, '8 PX'),
                       (MATTE_BORDER_10_PERCENT, '10%'),
                       (MATTE_BORDER_5_PERCENT, '5%')):
        _one_border(camera, guide, key, label)


@walkthrough('Give the matte an output aspect ratio', start_from=matte_border, role='hero',
             feature='matte', hero=ref(menu=RATIO))
def matte_ratio(camera, guide):
    ratio = ref(menu=RATIO)
    with guide.step(t'Choose {ratio.path()}'):
        camera.select_menu_item(ratio)
    camera.open_menu_item(ratio)
    with guide.step('Choose 16:9'):
        camera.hold_until('down', lambda menu: menu['selected_item']['value'] == RATIO_16_9)
    camera.press('menu')
    shot = _shot(camera, guide, 'View the photograph on a 16:9 matte')
    _check_matte(shot, 'WHITE', '5%', ratio=(16, 9), shrink=True)
    camera.wait_until(lambda: _saved(camera, enabled='on', shrink='on',
                                     ratio={'width': 16, 'height': 9}),
                      'MATTE ASPECT RATIO saved', seconds=10)

    with guide.step(t'Choose {ratio.path()} again'):
        camera.select_menu_item(ratio)
    camera.open_menu_item(ratio)
    with guide.step('Choose OFF'):
        camera.hold_until('up', lambda menu: menu['selected_item']['value'] == 0)
    camera.press('menu')
    shot = _shot(camera, guide, 'View the photograph with the matte ratio OFF')
    _check_matte(shot, 'WHITE', '5%', shrink=True)


@walkthrough('Turn MATTE off', start_from=matte_ratio, role='hero', feature='matte',
             hero=ref(menu=ENABLED))
def matte_off(camera, guide):
    shots = camera.word('Matte_shots')
    apply_menu_choice(camera, guide, ENABLED, 0, 'OFF')
    shot = _shot(camera, guide, 'View the photograph with MATTE OFF')
    assert shot['pixels'].shape[:2] == SOURCE[::-1], shot['pixels'].shape
    assert camera.word('Matte_shots') == shots
    camera.wait_until(lambda: _saved(camera, shrink='on'), 'MATTE OFF saved', seconds=10)


# The photograph sizes stock saves for each shaped window MATTE now accepts.
# A native aspect and an added aspect arrive as different frame fields; both
# reach the encoder as a Resize window. Desqueeze widens the saved JPEG, and
# the digital teleconverter keeps IMAGE SIZE while sampling a smaller window.
ASPECT_MODES = (
    ('native 16:9', dict(aspect='16:9'), (4896, 2760)),
    ('native 1:1', dict(aspect='1:1'), (3264, 3264)),
    ('added 4:3', dict(aspect='4:3'), (4352, 3264)),
)
DESQUEEZE_MODES = (
    ('desqueeze 1.25X', dict(desqueeze=1), (6128, 3264)),
)
TELECONVERTER_MODES = (
    ('teleconverter 35mm', dict(focal=1), (3920, 2608)),
    ('teleconverter 50mm', dict(focal=2), (2736, 1824)),
)


def _choose(camera, guide, item, index, label):
    """A setup choice whose screens are not the guide's subject."""
    apply_menu_choice(camera, guide, item, index, label,
                      row_step=False, choice_step=False, capture_commit=False)


def _choose_aspect(camera, guide, label):
    code = next(aspect.code for aspect in ASPECTS if aspect.label == label)
    if camera.word('shape_aspect_ratio') == code:
        return
    choose_aspect(camera, guide, label)


def _select_mode(camera, guide, mode):
    """Choose one shaped mode, changing only its own frame field."""
    if 'aspect' in mode:
        _choose_aspect(camera, guide, mode['aspect'])
    if 'desqueeze' in mode:
        _choose_aspect(camera, guide, '3:2')
        _choose(camera, guide, 'shape_desqueeze_item', mode['desqueeze'],
                DESQUEEZES[mode['desqueeze']])
    if 'focal' in mode:
        _choose_aspect(camera, guide, '3:2')
        _choose(camera, guide, 'shape_desqueeze_item', 0, 'OFF')
        choose_focal_length(camera, guide, mode['focal'])


def _old_copy_instructions(width, height):
    """Guest instructions of the retired CPU row copy: seven per 32-byte
    block through FM_cacheCopyLines, three per trailing word, and the
    row loop's call and arithmetic."""
    blocks, tail = divmod(width * 2, 32)
    return height * (7 * blocks + 3 * (tail // 4) + 10)


def _shaped_modes(camera, guide, modes, *, border='5%'):
    """Each mode is checked against its own unmatted shot and reports its
    per-shot cost beside the retired row copy's instruction model."""
    _choose(camera, guide, ENABLED, 0, 'OFF')
    plain = {}
    for label, mode, source in modes:
        _select_mode(camera, guide, mode)
        plain[label] = _shot(camera, guide, f'View {label} without a matte')
        assert plain[label]['pixels'].shape[:2] == source[::-1], \
            (label, plain[label]['pixels'].shape, source)
    _choose(camera, guide, ENABLED, 1, 'ON')
    timing = guide.report['timing'] = []
    for label, mode, source in modes:
        _select_mode(camera, guide, mode)
        shot = _shot(camera, guide, f'View {label} with a {border} white matte')
        geometry = _check_matte(shot, 'WHITE', border, source=source)
        _check_inset(shot, plain[label], geometry, source=source)
        assert (shot['state']['lastWidth'], shot['state']['lastHeight']) == \
            (geometry['width'], geometry['height']), (label, shot['state'])
        assert shot['state']['lastStatus'] == 0, (label, shot['state'])
        assert shot['state']['shrinkSetting'] == 0, (label, shot['state'])
        timing.append(dict(mode=label, source=list(source),
                           canvas=[geometry['width'], geometry['height']],
                           **shot['timing'],
                           old_copy_bytes=source[0] * source[1] * 2,
                           old_copy_instructions_model=_old_copy_instructions(*source)))
    with guide.step('Read the shaped matte per-shot timings'):
        guide.report['timing_summary'] = dict(
            placement='stock image_warp into the canvas inset',
            old_copy='retired CPU row copy through FM_cacheCopyLines',
            shots=len(timing),
            instructions=sum(row['instructions'] for row in timing),
            old_copy_instructions_model=sum(
                row['old_copy_instructions_model'] for row in timing))


@still_capture_inputs
@walkthrough('Prepare MATTE for a shaped photograph', role='test', feature='matte')
def matte_shaped_ready(camera, guide):
    """The scene and MATTE settings every shaped guide starts from, without
    the page tour the option guides record."""
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    _scene(camera, guide)
    camera.return_to_shooting()
    _choose(camera, guide, RATIO, 0, 'OFF')
    _choose(camera, guide, BORDER, MATTE_BORDER_5_PERCENT, '5%')
    _choose(camera, guide, COLOR, 0, 'WHITE')
    _choose(camera, guide, SHRINK, 0, 'OFF')
    _choose(camera, guide, ENABLED, 1, 'ON')
    _choose_aspect(camera, guide, '3:2')
    _choose(camera, guide, 'shape_desqueeze_item', 0, 'OFF')
    choose_focal_length(camera, guide, 0)


@walkthrough('Matte a native 16:9 photograph', start_from=matte_shaped_ready, role='test',
             feature='matte')
def matte_shaped(camera, guide):
    """The native 16:9 crop goes through the stock resize engine into the
    canvas inset."""
    _shaped_modes(camera, guide, ASPECT_MODES[:1])


@walkthrough('Matte a native 1:1 photograph', start_from=matte_shaped_ready, role='test',
             feature='matte')
def matte_shaped_square(camera, guide):
    """The native 1:1 crop goes through the stock resize engine into the
    canvas inset."""
    _shaped_modes(camera, guide, ASPECT_MODES[1:2])


@walkthrough('Matte an added 4:3 photograph', start_from=matte_shaped_ready, role='test',
             feature='matte')
def matte_shaped_added(camera, guide):
    """The added 4:3 crop goes through the stock resize engine into the
    canvas inset."""
    _shaped_modes(camera, guide, ASPECT_MODES[2:3])


@walkthrough('Matte a desqueezed photograph', start_from=matte_shaped_ready, role='test',
             feature='matte')
def matte_shaped_desqueeze(camera, guide):
    """The widened JPEG's Resize window goes through the stock resize engine
    into the canvas inset."""
    # 1.25X keeps the widened JPEG and its 8-pixel border inside the stock
    # panorama's encoder class, so this guide still proves the unity inset.
    _choose(camera, guide, BORDER, 8, '8 PX')
    _shaped_modes(camera, guide, DESQUEEZE_MODES, border='8 PX')


@walkthrough('Matte a 35 mm teleconverted photograph', start_from=matte_shaped_ready, role='test',
             feature='matte')
def matte_shaped_teleconverter_35(camera, guide):
    """The 35 mm window goes through the stock resize engine into the canvas
    inset."""
    _shaped_modes(camera, guide, TELECONVERTER_MODES[:1])


@walkthrough('Matte a 50 mm teleconverted photograph', start_from=matte_shaped_ready, role='test',
             feature='matte')
def matte_shaped_teleconverter_50(camera, guide):
    """The 50 mm window goes through the stock resize engine into the canvas
    inset."""
    _shaped_modes(camera, guide, TELECONVERTER_MODES[1:2])
