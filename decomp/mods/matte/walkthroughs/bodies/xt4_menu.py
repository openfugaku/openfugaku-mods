"""X-T4 2.12: IMAGE QUALITY SETTING > PHOTO BORDER in the Focal menu, every value of its four rows through the
keypad, and the photos saved with it.

With SHRINK TO FIT, as it is in the photos here, the photo is scaled down inside its own frame, so a file with a border is
never larger than the photo without one.
Each saved photo is measured: the file's size and the size its Exif states, the border's width in pixels on every side
and its color, and the picture inside, which must be the whole photo of the same scene without MATTE, scaled down. The
preview and the thumbnail inside the file must show the same border."""
from io import BytesIO
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.stock import capture

from emulator.viewer.xt4_212 import focal_nav as nav

GROUP, COLOR, SIZE, SHRINK, RATIO = 'PHOTO BORDER', 'BORDER COLOR', 'BORDER SIZE', 'SHRINK TO FIT', 'BORDER ASPECT RATIO'
COLORS = {'WHITE': 255, 'BLACK': 0, '50% GRAY': 128}
SIZES = ['OFF', *(f'{percent}%' for percent in range(1, 26))]
SAME, EQUAL = 'SAME AS PHOTO', 'EQUAL BORDER'
RATIOS = {SAME: (-1, -1), EQUAL: (0, 0), '17:6': (17, 6), '65:24': (65, 24), '2.35:1': (47, 20), '21:9': (7, 3), '16:9': (16, 9),
          '3:2': (3, 2), '1.43:1': (143, 100), '4:3': (4, 3), '5:4': (5, 4), '7:6': (7, 6), '1:1': (1, 1)}
AS_PHOTO, FIXED = 1, 2          # enum MatteStoredRatio
LARGE, SMALL = (6240, 4160), (3120, 2080)       # the photos of image sizes L and S at 3:2
SMALL_3_2 = 9                                   # its place in IMAGE SIZE, after L (twice) and M, each at 3:2, 16:9 and 1:1
# (BORDER SIZE, BORDER COLOR, BORDER ASPECT RATIO), the file and the photo in it. lib/matte/inset/four-taps/tests checks the
# layout of every size and ratio.
LARGE_PHOTOS = [('5%', 'WHITE', SAME, (6240, 4160), (5676, 3784)), ('5%', 'WHITE', EQUAL, (5968, 4160), (5424, 3616)),
                ('12%', 'WHITE', EQUAL, (5680, 4152), (4580, 3052))]
SMALL_PHOTOS = [('1%', '50% GRAY', EQUAL, (3088, 2080), (3028, 2020)),
                ('5%', 'WHITE', '3:2', (3120, 2080), (2712, 1808)),
                ('5%', 'BLACK', '1:1', (2080, 2080), (1888, 1258)),
                ('25%', 'WHITE', EQUAL, (2672, 2080), (1780, 1188))]
EXIF_IFD, PIXEL_X, PIXEL_Y = 0x8769, 0xa002, 0xa003
RINGING = 16                    # pixels on either side of the photo's edge that share JPEG blocks with it


def _observed(guide, name, **values):
    """Keep what the guide saw in its report while it runs, and in the run's log."""
    guide.report.setdefault(name, []).append(values)
    print(f'Observed {name}: {values}', flush=True)


def _exif_size(data):
    """The size a JPEG's Exif states."""
    from PIL import Image
    with Image.open(BytesIO(data)) as image:
        fields = image.getexif().get_ifd(EXIF_IFD)
    return int(fields[PIXEL_X]), int(fields[PIXEL_Y])


def _choice(camera):
    """The mod's own state: percent (0 is OFF), color, ratio width and height."""
    enabled, color, border, kind = (nav.mod_int(camera, f'Matte_{name}')
                                    for name in ('enabled', 'colorSetting', 'borderSetting', 'ratioKind'))
    sides = [struct.unpack('<H', camera.read(camera.mod_address(f'Matte_{name}'), 2))[0]
             for name in ('ratioWidth', 'ratioHeight')]
    return (border - 1000 if enabled else 0, color, *(sides if kind == FIXED else RATIOS[SAME if kind == AS_PHOTO else EQUAL]))


@walkthrough('Choose PHOTO BORDER on the X-T4', role='test')
def matte_rows(camera, guide):
    nav.open_page(camera)
    nav.enter_group(camera, GROUP)
    rows = {COLOR: 'WHITE', SIZE: 'OFF', SHRINK: 'ON', RATIO: SAME}
    assert nav.row_labels(camera) == list(rows)
    assert nav.row_values(camera, list(rows)) == rows
    assert nav.walk_picker(camera, guide, COLOR, lambda: _choice(camera)[1]) == list(COLORS)
    assert nav.walk_picker(camera, guide, SIZE, lambda: _choice(camera)[0]) == SIZES
    assert nav.walk_picker(camera, guide, SHRINK, lambda: nav.mod_int(camera, 'Matte_shrinkSetting')) == ['OFF', 'ON']
    assert nav.walk_picker(camera, guide, RATIO, lambda: _choice(camera)[2:], RATIOS) == list(RATIOS)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert _choice(camera) == (0, 0, -1, -1) and nav.mod_int(camera, 'Matte_shrinkSetting') == 1
    assert camera.focal_health().error == 0


def _choose(camera, guide, size, color='WHITE', ratio=SAME):
    nav.open_page(camera)
    nav.enter_group(camera, GROUP)
    wanted = {COLOR: color, SIZE: size, RATIO: ratio}
    shown = nav.row_values(camera, list(wanted))
    for row, choice in wanted.items():
        if shown[row] != choice:
            with guide.step(f'Choose {row} > {choice}'):
                nav.open_picker(camera, row)
                nav.apply_choice(camera, {COLOR: list(COLORS), SIZE: SIZES, RATIO: list(RATIOS)}[row].index(choice))
                nav.wait_row_shows(camera, row, choice)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert _choice(camera) == (SIZES.index(size), list(COLORS).index(color), *RATIOS[ratio])


def _shoot(camera, guide, text):
    with guide.step(text):
        photo = camera.take_photo()
    data = camera.card_file(photo['path'].removeprefix('C:'))
    size = (photo['width'], photo['height'])
    stated = _exif_size(data)
    _observed(guide, 'photo', path=photo['path'], size=size, exif_size=stated, bytes=len(data), step=text)
    assert stated == size, ('Exif', stated, size)
    return data, size, photo['path'].removeprefix('C:')


def _levels(data):
    """The JPEG's Y, Cb and Cr, rows by columns by three."""
    import numpy as np
    from PIL import Image
    with Image.open(BytesIO(data)) as image:
        return np.asarray(image.convert('YCbCr')).astype(np.int16)


def border(levels, luma):
    """(left, top, right, bottom): how far a solid border of that luma reaches in from each edge."""
    import numpy as np
    away = abs(levels[:, :, 0] - luma)
    columns, rows = np.flatnonzero(away.mean(axis=0) > 1), np.flatnonzero(away.mean(axis=1) > 1)
    height, width = away.shape
    return int(columns[0]), int(rows[0]), int(width - 1 - columns[-1]), int(height - 1 - rows[-1])


def _small_pictures(data):
    """The preview and the thumbnail inside a JPEG the camera saved."""
    from PIL import Image
    found = {}
    at = data.find(b'\xff\xd8', 2)
    while at >= 0 and len(found) < 2:
        try:
            with Image.open(BytesIO(data[at:])) as image:
                if image.size in ((160, 120), (640, 480)):
                    image.load()
                    found.setdefault(image.size, data[at:])
        except (OSError, SyntaxError):
            pass
        at = data.find(b'\xff\xd8', at + 2)
    return found


def _measure(guide, data, size, reference, wanted):
    """One saved photo against the photo of the same scene without MATTE."""
    import numpy as np
    from PIL import Image
    percent, color, ratio, file_size, photo_size = wanted
    name, luma = f'{percent} {color} {ratio}', COLORS[color]
    assert size == file_size, (name, size, file_size)
    levels = _levels(data)
    left, top = ((outer - inner) // 2 for outer, inner in zip(file_size, photo_size))
    # The solid color, up to the JPEG blocks that the photo shares.
    solid = np.ones(levels.shape[:2], bool)
    solid[max(0, top - RINGING):size[1] - top + RINGING, max(0, left - RINGING):size[0] - left + RINGING] = False
    spread = abs(levels[solid] - (luma, 128, 128)).max(axis=0).tolist()
    # The photo inside it, against the whole scene brought to the same size.
    inside = levels[top:size[1] - top, left:size[0] - left]
    scene = np.asarray(Image.fromarray(reference.astype(np.uint8), 'YCbCr').resize(photo_size, Image.Resampling.BICUBIC))
    room = 32
    middle = inside[room:-room, room:-room]

    def difference(dx, dy):
        """How far the photo is from the scene moved by (dx, dy), once each of the scene's levels is matched to its
        mean level in the photo: the camera meters every photo anew, so the two can differ in brightness."""
        moved = scene[room + dy:photo_size[1] - room + dy, room + dx:photo_size[0] - room + dx, 0].ravel()
        seen = middle[:, :, 0].ravel()
        level = np.bincount(moved, seen, 256) / np.maximum(np.bincount(moved, minlength=256), 1)
        return float(abs(seen - level[moved]).mean())
    here = difference(0, 0)
    off = min(difference(dx, dy) for dx, dy in ((8, 0), (-8, 0), (0, 8), (0, -8)))
    _observed(guide, 'border', choice=name, file=size, photo=photo_size, sides=(left, top), solid=spread,
                      inside=here, moved=off)
    assert max(spread) <= 2, (name, spread)
    assert here < 1.5 and off > here, (name, here, off)
    if ratio == SAME:           # a share of each side; otherwise the narrowest border is one of the longer side
        shares = [100 * edge / side for edge, side in zip((left, top), photo_size)]
    else:
        shares = [100 * min(left, top) / max(photo_size)]
    assert all(abs(share - int(percent[:-1])) < .2 for share in shares), (name, shares)
    if color == 'WHITE':        # every part of the scene is darker than white, so the border's edge shows
        # A border that ends inside a JPEG block shows the photo's ringing up to the block's own edge.
        assert all(b - 8 < a <= b + 1 for a, b in zip(border(levels, luma), (left, top, left, top))), (
            name, border(levels, luma), (left, top))
    # The preview and the thumbnail hold the whole file, centered on black.
    small = _small_pictures(data)
    assert set(small) == {(160, 120), (640, 480)}, (name, sorted(small))
    for (width, height), picture in small.items():
        whole = _levels(picture)
        scale = min(width / size[0], height / size[1])
        edge = (height - size[1] * scale) / 2, (width - size[0] * scale) / 2
        thick = min(left, top) * scale
        if thick < 4:           # thinner than a JPEG block can keep solid
            continue
        row, column = round(edge[0] + thick / 2), width // 2
        seen = int(whole[row, column, 0])
        _observed(guide, 'small_picture', choice=name, size=(width, height), row=row, luma=seen)
        assert abs(seen - luma) <= 24, (name, (width, height), row, seen)


@still_capture_inputs
@walkthrough('Save photos with a border on the X-T4', role='test')
def saved_photos(camera, guide):
    capture.prepare(camera, guide)
    assert _choice(camera)[0] == 0
    data, size, _ = _shoot(camera, guide, 'Take a photo without MATTE')
    assert size == LARGE, size
    scene = _levels(data)
    for wanted in LARGE_PHOTOS:
        _choose(camera, guide, *wanted[:3])
        data, size, _ = _shoot(camera, guide, f'Take a photo with a {wanted[1]} border of {wanted[0]}')
        _measure(guide, data, size, scene, wanted)
    _choose(camera, guide, 'OFF')
    _, size, _ = _shoot(camera, guide, 'Take a photo without MATTE again')
    assert size == LARGE, size
    assert camera.focal_health().error == 0


@still_capture_inputs
@walkthrough('Save small photos in every color and with a ratio on the X-T4', role='test')
def small_photos(camera, guide):
    capture.prepare(camera, guide)
    nav.open_page(camera)
    with guide.step('Choose IMAGE SIZE > S 3:2'):
        nav.open_picker(camera, 'IMAGE SIZE')
        nav.apply_choice(camera, SMALL_3_2)
    nav.close_page(camera)
    data, size, _ = _shoot(camera, guide, 'Take a small photo without MATTE')
    assert size == SMALL, size
    scene = _levels(data)
    for wanted in SMALL_PHOTOS:
        _choose(camera, guide, *wanted[:3])
        data, size, _ = _shoot(camera, guide, 'Take a small photo with BORDER SIZE {}, {}, ratio {}'.format(*wanted[:3]))
        _measure(guide, data, size, scene, wanted)
    assert camera.focal_health().error == 0


def _set(camera, guide, row, choice):
    with guide.step(f'Choose {row} > {choice}'):
        nav.open_page(camera)
        nav.choose_label(camera, row, choice)
        nav.wait_row_shows(camera, row, choice)
        nav.close_page(camera)


def _raf_preview(camera, path):
    """The JPEG inside the RAF saved beside a photo."""
    from tools.photo_files import raf_photo_metadata
    raf = bytes(camera.board.card_medium(0).read(path.replace('.JPG', '.RAF'), max_bytes=64 << 20))
    preview, = raf_photo_metadata(raf, path)['previews']
    return _levels(raf[preview['offset']:preview['offset'] + preview['bytes']])


@still_capture_inputs
@walkthrough('Save photos with a border, CLARITY and FINE+RAW on the X-T4', role='test')
def clarity_photos(camera, guide):
    """With Clarity the camera makes the JPEG with another list of steps, whose header is of another kind. Both lists, each
    with a RAF beside the JPEG, which stays without a border, and Clarity without one; `saved_photos` has the fourth case."""
    capture.prepare(camera, guide)
    wanted = LARGE_PHOTOS[0]
    for clarity, qualities in (('+5', ('FINE+RAW', 'FINE')), ('0', ('FINE+RAW',))):
        _set(camera, guide, 'CLARITY', clarity)
        _set(camera, guide, 'IMAGE QUALITY', qualities[0])
        _choose(camera, guide, 'OFF')
        data, size, _ = _shoot(camera, guide, f'Take a photo with CLARITY {clarity} without MATTE')
        assert size == LARGE, size
        scene = _levels(data)
        _choose(camera, guide, *wanted[:3])
        for quality in qualities:
            if quality != qualities[0]:
                _set(camera, guide, 'IMAGE QUALITY', quality)
            data, size, path = _shoot(camera, guide, f'Take a {quality} photo with CLARITY {clarity} and a border')
            _measure(guide, data, size, scene, wanted)
            if quality == 'FINE+RAW':
                assert border(_raf_preview(camera, path), 255) == (0, 0, 0, 0), path
    assert camera.focal_health().error == 0
