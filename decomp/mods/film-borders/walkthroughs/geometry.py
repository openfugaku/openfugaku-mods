"""35-TO-120 on the saved JPEG at the camera's true capture sizes: every DIGITAL FOCAL LENGTH (the
teleconverter's 35 and 50 mm keep a centered part of the plane and scale it up), L, M and S, at 3:2 and
16:9, and at 35 and 50 mm the crop saved at its own size, the default. Every sprocket hole must lie wholly inside the saved picture, at the layout's size and place, and
the rebate between the edge and the holes must carry the edge print, top and bottom. The DATE STAMP is on:
it must sit inside the frame, above the bottom row of holes, clear of every hole and of the rebate's print.

The 20261105c card drew the frame on the whole plane; at 35 mm the encoder's window cut the rebate off
and halved the holes, while every emulator check shot at 28 mm."""
from io import BytesIO
from pathlib import Path
import sys

import numpy as np
from PIL import Image
from scipy import ndimage

import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.developed_effects import choose_aspect
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus
from tools.walkthroughs.teleconverter import CROP, FOCAL_LENGTHS, NATIVE_SIZE, choose_focal_length, offered
from tools.walkthroughs.framing.size import SIZES, choose_size

from decomp.mods.lib.film_border.tests import film_border_host

SCENE_WIDTH, SCENE_HEIGHT = 4896, 3264
CONVERSION = 4
SHAPES = ('3:2', '16:9')
SIZE_OF = {aspect.label: aspect.dimensions for aspect in ASPECTS}
# Bodies without DIGITAL FOCAL LENGTH (an interchangeable lens, the X30) save the 28 mm picture only.
TELECONVERTER = offered()


def _settings(upscale):
    """The date stamp on, and whether the encoder enlarges a 35 or 50 mm crop to the IMAGE SIZE."""
    settings = {'date-stamp': {'on': 'on'}}
    if TELECONVERTER:
        settings['teleconverter'] = {'upscale_jpeg': upscale}
    return {'FUJIMOD/SETTINGS.JSN': (json.dumps(settings)+'\n').encode()}


def _scene(camera, guide):
    """Flat mid gray with a dark and a bright block at the center: black holes and cream print both stand out.
    The blocks give live view the detail a shooting frame must show (scene.require_scene), and their light
    averages to the gray's, so auto exposure keeps the gray darker than the print. At 50 mm, where the picture
    is the plane's middle 56 %, they stay out of its top and bottom quarters and right of the gray check_frame samples."""
    rgb = np.full((SCENE_HEIGHT, SCENE_WIDTH, 3), 120, np.uint8)
    rgb[1280:1984, 1920:2448] = 40
    rgb[1280:1984, 2448:2976] = 160
    with guide.fixture('A flat gray picture with a dark and a bright block at the center'):
        camera.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, rgb.tobytes())


def check_frame(y, focal):
    """The saved frame's holes and edge print against lib/film-border's layout at the saved size. The
    frame is laid out on the encoder's window and scaled with it, so the saved JPEG shows the layout of
    its own size to within the scaling's rounding. Returns measurements for the report."""
    height, width = y.shape
    status, l = film_border_host.layout(film_border_host.build(), CONVERSION, width, height)
    assert status == 0, status
    short = min(width, height)
    tolerance = max(4.0, short * 0.006)
    gray = float(np.median(y[height//3:2*height//3, width//8:width//4]))
    dark = y < gray * 0.35
    found = {}
    for side, rows in (('top', slice(0, height//4)), ('bottom', slice(height - height//4, height))):
        labels, _ = ndimage.label(dark[rows])
        boxes = []
        for box in ndimage.find_objects(labels):
            h, w = box[0].stop - box[0].start, box[1].stop - box[1].start
            if h * w < l.hole_w * l.hole_h // 3:
                continue        # the blocks are elsewhere; JPEG specks are tiny
            y0 = box[0].start + (rows.start or 0)
            boxes.append((box[1].start, y0, w, h))
        boxes.sort()
        assert len(boxes) == l.hole_count, (side, 'holes', len(boxes), l.hole_count, boxes[:3])
        for x0, y0, w, h in boxes:
            # Wholly inside the saved picture, with picture beyond it on every side.
            assert x0 > 0 and y0 > 0 and x0 + w < width and y0 + h < height, (side, 'hole touches the edge', x0, y0, w, h)
            assert abs(w - l.hole_w) <= tolerance and abs(h - l.hole_h) <= tolerance, \
                (side, 'hole size', (w, h), (l.hole_w, l.hole_h))
            want_y = l.hole_y if side == 'top' else height - l.hole_y - l.hole_h
            assert abs(y0 - want_y) <= tolerance, (side, 'hole row', y0, want_y)
        pitch = np.diff([b[0] for b in boxes])
        assert np.all(np.abs(pitch - l.hole_pitch) <= tolerance), (side, 'pitch', pitch.min(), pitch.max(), l.hole_pitch)
        # The rebate between the edge and the holes carries pale print over the picture.
        rebate = y[2:l.hole_y - 2] if side == 'top' else y[height - l.hole_y + 2:height - 2]
        printed = rebate > gray + 25
        fraction = float(printed.mean())
        assert fraction > 0.02, (side, 'edge print in the rebate', fraction)
        found[side] = dict(holes=len(boxes), first=boxes[0], print_fraction=round(fraction, 4))
        found[side + '_boxes'] = boxes
    return dict(size=(width, height), focal=focal, gray=gray, layout=dict(
        hole_w=l.hole_w, hole_h=l.hole_h, hole_y=l.hole_y, pitch=l.hole_pitch, count=l.hole_count), **found)


def check_stamp(camera, ycc, found, l):
    """The date stamp's box (window pixels, scaled to the saved picture) lies above the bottom hole row and
    meets no hole; its orange ink is there and nowhere in the bottom rebate."""
    height, width = ycc.shape[:2]
    assert camera.word(camera.symbols['date_stamp_last_status']) == 0
    window = [camera.word(camera.symbols['x70_still_last_window'] + 4*i) for i in range(4)]
    box = [camera.word(camera.symbols['date_stamp_last_box'] + 4*i) for i in range(4)]
    sx, sy = width/window[2], height/window[3]
    x0, y0, x1, y1 = box[0]*sx, box[1]*sy, (box[0]+box[2])*sx, (box[1]+box[3])*sy
    hole_row = height - l.hole_y - l.hole_h
    assert y1 <= hole_row, ('the stamp sits above the bottom holes', (x0, y0, x1, y1), hole_row)
    for hx, hy, hw, hh in found['top_boxes'] + found['bottom_boxes']:
        assert x1 <= hx or hx + hw <= x0 or y1 <= hy or hy + hh <= y0, ('the stamp meets a hole', (x0, y0, x1, y1))
    orange = (ycc[..., 2] > 150) & (ycc[..., 1] < 110)      # the stamp's LED orange: high Cr, low Cb
    inside = orange[int(y0):int(y1)+1, int(x0):int(x1)+1].sum()
    assert inside > 50, ('the stamp is drawn where its box says', int(inside))
    assert not orange[height - l.hole_y:].any(), 'no stamp ink in the bottom rebate'
    return dict(stamp=[round(v) for v in (x0, y0, x1, y1)], hole_row=hole_row)


def _geometry(camera, guide, focal_index, shape, upscale):
    focal = FOCAL_LENGTHS[focal_index]
    manual_focus(camera, guide)
    _scene(camera, guide)
    apply_menu_choice(camera, guide, 'borders_enabled_item', 1, 'ON')
    apply_menu_choice(camera, guide, 'borders_style_item', CONVERSION, '35-TO-120')
    if shape != '3:2':
        choose_aspect(camera, guide, shape)
    results = guide.report['geometry'] = []
    for size_index, size_label in enumerate(SIZES if upscale else SIZES[:1]):
        choose_size(camera, guide, size_index)
        if TELECONVERTER:
            choose_focal_length(camera, guide, focal_index)   # a size or shape change may turn it off
        camera.return_to_shooting()
        photo = camera.take_photo()
        with guide.step(f'View a 35-TO-120 photograph at {focal}, {size_label} {shape}'):
            size = SIZE_OF[shape][size_index] if upscale else NATIVE_SIZE[focal]
            with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
                assert image.size == size, (image.size, size)
                ycc = np.asarray(image.convert('YCbCr'), dtype=float)
            assert camera.word(camera.symbols['borders_last_status']) == 0
            result = check_frame(ycc[..., 0], focal)
            _, l = film_border_host.layout(film_border_host.build(), CONVERSION, size[0], size[1])
            result.update(check_stamp(camera, ycc, result, l))
            del result['top_boxes'], result['bottom_boxes']
            window = [camera.word(camera.symbols['x70_still_last_window'] + 4*i) for i in range(4)]
            # The frame's raster is the encoder's window: the teleconverter's share of the plane.
            assert abs(window[2] - SCENE_WIDTH * CROP[focal]) <= 8, ('window', window, focal)
            result.update(shape=shape, image_size=size_label, window=window)
            results.append(result)


def _guide(focal_index, shape, upscale=True):
    focal = FOCAL_LENGTHS[focal_index]

    def run(camera, guide):
        _geometry(camera, guide, focal_index, shape, upscale)
    run.__name__ = f'conversion_{focal}_{shape.replace(":", "x")}{"" if upscale else "_native"}'
    sizes = 'L, M and S' if upscale else 'L, the crop saved at its own size'
    return card_files(_settings(upscale))(walkthrough(
        f'Check 35-TO-120 holes, edge print and date stamp at {focal}, {shape}, {sizes}')(run))


conversion_28mm_3x2 = _guide(0, '3:2')
conversion_28mm_16x9 = _guide(0, '16:9')
if TELECONVERTER:
    conversion_35mm_3x2 = _guide(1, '3:2')
    conversion_50mm_3x2 = _guide(2, '3:2')
    conversion_35mm_16x9 = _guide(1, '16:9')
    conversion_50mm_16x9 = _guide(2, '16:9')
    conversion_35mm_3x2_native = _guide(1, '3:2', upscale=False)
    conversion_50mm_3x2_native = _guide(2, '3:2', upscale=False)
