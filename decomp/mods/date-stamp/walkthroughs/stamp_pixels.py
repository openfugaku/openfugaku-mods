"""Shared checks of the date stamp on a saved JPEG: the stamp is rendered by
the same stamp.c the camera runs (compiled for the host) over the stamp-off
photograph of the same scene, and the stamped photograph must match it inside
the stamp's box, far better than the unstamped one does, and match the
unstamped photograph outside it."""
from importlib.util import module_from_spec, spec_from_file_location
from io import BytesIO
from pathlib import Path

import numpy as np
from PIL import Image

from tools.walkthroughs.framing.outcomes import ASPECTS, manual_focus
from tools.walkthroughs import saved_settings

_MODEL = Path(__file__).resolve().parents[1]/'tests/stamp_model.py'
_spec = spec_from_file_location('date_stamp_model', _MODEL)
model = module_from_spec(_spec)
_spec.loader.exec_module(model)

SCENE = (4896, 3264)
STORED_STYLE = {'ORANGE LED': 'orange', 'WHITE': 'white', 'YELLOW': 'yellow'}
STORED_FORMAT = {'YMD': 'year_month_day', 'DMY': 'day_month_year', 'MDY': 'month_day_year', 'TIME': 'time'}
STORED_CORNER = {'RIGHT': 'right', 'LEFT': 'left'}
DEFAULTS = dict(on='off', style='orange', format='year_month_day', corner='right')
EXIF, DATE_TIME_ORIGINAL = 0x8769, 0x9003
OUTSIDE_TOLERANCE = 2.0      # mean level change away from the stamp: the same exposure
# The saved JPEG is image_warp's output, not the plane the stamp is drawn on:
# the stamp lands 2 pixels right and 1 down of the renderer's box in every
# aspect (measured in the 17:6, 2.35:1, 65:24, 3:2, 4:3 and 5:4 runs: the best
# match of the +-3 pixel window was (2, 1) each time, 1.1-1.9 levels of error,
# against 5.6 at no shift in the smallest boxes; 65:24 FINE+RAW lands 5 down:
# (2, 5), 1.6 levels). The comparison searches this window around the box and
# records the shift.
SHIFT_WINDOW = 6
# Virtual seconds of auto exposure settling before a shot. Exposure follows
# the shots, not the seconds (a flat field read the same CFA values with 3 or
# 12 seconds between shots), and each virtual second costs about 2.6 CPU
# seconds of the 60 a walkthrough has, so one is enough after a menu visit.
SETTLE_SECONDS = 1
WARMUP_SHOTS = 1             # exposure-settling shot on the new scene


def settle(camera):
    from emulator.viewer.x70_110.walkthrough import TICKS_PER_SECOND
    target = camera.board.virtual_ticks + SETTLE_SECONDS * TICKS_PER_SECOND
    camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'REC auto exposure settling',
                      seconds=SETTLE_SECONDS + 1, until_tick=target)


def flat_scene(camera, guide, level=100, warmup=None, *, live_detail=False):
    """MF and a flat mid field, so every style contrasts with it; one shot
    lets exposure settle on the new scene."""
    manual_focus(camera, guide)
    width, height = SCENE
    rgb = np.full((height, width, 3), level, np.uint8)
    if live_detail:
        # Leave both stamp corners flat while keeping visible scene detail.
        rgb[height//6:height//2, width//4:width//2] = max(0, level - 45)
        rgb[height//6:height//2, width//2:width*3//4] = min(255, level + 45)
        rgb[height*7//8:] = max(0, level - 35)
    description = 'Two gray patches above clear stamp corners' if live_detail else 'A flat mid-dark scene'
    with guide.fixture(description):
        camera.set_scene_rgb(*SCENE, rgb.tobytes())
    camera.return_to_shooting()
    # Auto exposure on a flat field of level 72 hunted between two steps (CFA
    # mean 1625.7 and 1636.7) from one shot to the next, however long it
    # settled, so the OFF and ON shots of a RAW pair were a step apart. Levels
    # 100 and 140 give the same CFA values shot after shot after one warm-up
    # shot (1576.33 x3 and 1673.16 x3), so the scene is level 100.
    for _ in range(WARMUP_SHOTS if warmup is None else warmup):
        camera.take_photo()


def settings(camera):
    """The date-stamp section of FUJIMOD/SETTINGS.JSN with defaults filled in, or None."""
    section = saved_settings.section(camera, 'date-stamp', {})
    if section is None:
        return None
    return {**DEFAULTS, **section}


def saved(camera, **expected):
    return settings(camera) == {**DEFAULTS, **expected}


def clock_of(jpeg):
    """The camera clock at capture: EXIF DateTimeOriginal of the JPEG."""
    with Image.open(BytesIO(jpeg)) as image:
        stamp = image.getexif().get_ifd(EXIF)[DATE_TIME_ORIGINAL]
    date, time = stamp.split()
    year, month, day = (int(v) for v in date.split(':'))
    hour, minute, _ = (int(v) for v in time.split(':'))
    return dict(year=year - 2000, month=month, day=day, hour=hour, minute=minute)


def ycc(jpeg):
    """Stored planes (Y, Cb, Cr) of a JPEG at full resolution, without the RGB round trip."""
    with Image.open(BytesIO(jpeg)) as image:
        image.draft('YCbCr', image.size)
        assert image.mode == 'YCbCr', image.mode
        return np.asarray(image, dtype=np.uint8).copy()


def expect(off, style, fmt, corner, clock, negative=False):
    """(expected planes of the bottom rows, first row, box): the OFF photograph
    with the stamp the camera draws, in a negative's inks when it is one. Only the bottom tenth is packed; the
    stamp lies inside it (digits are 3 % tall, one and a quarter digits up)."""
    height, width = off.shape[:2]
    first = height - height // 8
    plane = np.empty((height, width * 2), np.uint8)
    rows = off[first:]
    plane[first:] = model.from_ycc(rows[..., 0], rows[:, 0::2, 1], rows[:, 0::2, 2])
    status, box = model.draw(plane, model.text(fmt, **clock), style, corner, negative)
    assert status == 0, ('the renderer refused this frame', off.shape, status)
    assert box[1] >= first, (box, first)
    bottom = plane[first:]
    out = np.empty((height - first, width, 3), np.uint8)
    out[:, 0::2, 0] = bottom[:, 0::4]
    out[:, 1::2, 0] = bottom[:, 1::4]
    out[:, :, 1] = np.repeat(bottom[:, 2::4], 2, axis=1)
    out[:, :, 2] = np.repeat(bottom[:, 3::4], 2, axis=1)
    return out, first, box


def check(guide, on_jpeg, off_jpeg, *, style='ORANGE LED', fmt='YMD', corner='RIGHT', label='stamp',
          negative=False, visible=5):
    """Asserts on_jpeg carries the stamp (style, fmt, corner) over off_jpeg's scene.
    visible: the least mean level change the stamp makes in its box."""
    on, off = ycc(on_jpeg), ycc(off_jpeg)
    assert on.shape == off.shape, (on.shape, off.shape)
    clock = clock_of(on_jpeg)
    # A TIME stamp can straddle a minute between EXIF and the pass.
    candidates = [clock] + ([dict(clock, minute=clock['minute'] + 1)] if fmt == 'TIME' and clock['minute'] < 59 else [])
    errors, shifts = {}, {}
    for candidate in candidates:
        want, first, box = expect(off, style, fmt, corner, candidate, negative)
        x, y, w, h = box
        want = want[y - first:y - first + h, x:x + w].astype(float)
        found = []
        for dy in range(-SHIFT_WINDOW, SHIFT_WINDOW + 1):
            for dx in range(-SHIFT_WINDOW, SHIFT_WINDOW + 1):
                got = on[y + dy:y + dy + h, x + dx:x + dx + w].astype(float)
                if got.shape == want.shape:
                    found.append((np.abs(got - want).mean(), dx, dy))
        errors[candidate['minute']], *shifts[candidate['minute']] = min(found)
    minute = min(errors, key=errors.get)
    inside_error = errors[minute]
    shift = tuple(int(v) for v in shifts[minute])
    shown = np.abs(on[y:y + h, x:x + w].astype(float) - off[y:y + h, x:x + w]).mean()
    # Away from the stamp, a coarse grid of pixels: the exposure is unchanged.
    grid = np.abs(on[::8, ::8].astype(float) - off[::8, ::8])
    gy, gx = slice(y // 8, y // 8 + h // 8 + 2), slice(x // 8, x // 8 + w // 8 + 2)
    area = grid[gy, gx].size
    outside_mean = (grid.sum() - grid[gy, gx].sum()) / (grid.size - area)
    report = dict(label=label, style=style, format=fmt, corner=corner, box=box, shift=shift, minute=minute,
                  stamp_over_off=round(float(shown), 3), stamp_vs_expected=round(float(inside_error), 3),
                  outside=round(float(outside_mean), 3))
    guide.report.setdefault('stamps', []).append(report)
    assert shown > visible, ('the stamp is visible against the unstamped photograph', report)
    assert inside_error < 0.4 * shown, ('the stamp matches the renderer inside its box', report)
    assert outside_mean < OUTSIDE_TOLERANCE, ('nothing changes outside the box', report)
    return report


def absent(on_jpeg, off_jpeg):
    """OFF: the second photograph equals the first scene everywhere (same exposure)."""
    on, off = ycc(on_jpeg), ycc(off_jpeg)
    assert on.shape == off.shape
    delta = np.abs(on[::8, ::8].astype(float) - off[::8, ::8]).mean()
    assert delta < OUTSIDE_TOLERANCE, ('no stamp: the photographs agree', delta)
    return delta


def size_of(aspect_label, quality=None):
    return ASPECTS[[a.label for a in ASPECTS].index(aspect_label)].dimensions[0]
