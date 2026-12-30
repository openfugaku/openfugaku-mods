"""X-S10 3.11: DESQUEEZE JPEG saves the photograph at its corrected shape, alone and with ASPECT RATIO.

Photographs in one session at L 3:2 with DESQUEEZE 1.50X: DESQUEEZE JPEG OFF, ON, ON with ASPECT RATIO 65:24, and
ON with FINE+RAW.
The sizes are known: 4160 rows make 2776 and the 65:24 crop's 2304 rows make 1536, each the nearest multiple of 8;
OFF leaves 6240x4160. The JPEG and its Exif pixel dimensions must agree.

The OFF photograph is the reference for the pixels. The guide averages its rows on the host, by its own arithmetic
(exact row coverage in floating point, not the mod's fixed-point reducer), and each corrected photograph must be that
picture, far from the same rows cut off at the new height. FINE+RAW encodes two pictures of a main still's width, the
JPEG and the RAF's preview: each must be reduced once, from its own rows.

The FPXR preview: a 3:2 one stays 640x480 with its picture reduced between black bars, a 65:24 one is 640x240 reduced to
640x160. The emulator draws no picture into that plane (it reads as zeros), so the guide sees the sizes and the bars;
lib/picture-shape/xp4/stretched-still/tests check the preview's picture rows on the host. The plane also keeps what the mod
wrote for the photographs before, so the OFF photograph comes first and the 65:24 one after a single ON one.

The second guide photographs strong grain. Stock encodes a picture again, with coarser tables, when the JPEG passes nine
tenths of the room it keeps for one (L FINE: 17.5 MB), and the picture must still be reduced once."""
from io import BytesIO

import numpy as np
from PIL import Image

from decomp.mods.jpeg_max.inspect_jpeg import embedded_preview
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, distance, planes

L = (6240, 4160)
SHAPE = ('SHAPE & ASPECT',)                   # the I.Q. page with the DESQUEEZE rows
CROP = (928, 2304)                          # aspect-ratio's 65:24 rows of the L picture: first, count
DESQUEEZED, DESQUEEZED_CROP = 2776, 1536
PREVIEW = (640, 480)
PREVIEW_PICTURE, PREVIEW_CROP = (27, 426), (120, 240)
PREVIEW_DESQUEEZED, PREVIEW_DESQUEEZED_CROP = 284, 160
BLACK = (0, 128, 128)
GRAIN = 24                                  # levels: L FINE passes stock's bound at 2776 rows too
ENCODES = 0x03379228 + 8                    # the main still's encode request: how often stock encoded the last one
EXIF, PIXEL_X, PIXEL_Y = 0x8769, 0xa002, 0xa003


def _scene(grain=0):
    """A BMP whose rows all differ: a vertical ramp under slanted bands, colored differently left and right, and under
    colored grain two pixels wide of up to `grain` levels."""
    y, x = np.mgrid[0:L[1] // 4, 0:L[0] // 4]
    ramp, band = y * 150 // (L[1] // 4) + 50, ((x // 3 + y * 2) // 90 % 2) * 40
    picture = np.stack((ramp + band, ramp + x * 40 // (L[0] // 4), 230 - ramp + band), -1).clip(0, 255)
    picture = Image.fromarray(picture.astype(np.uint8)).resize(L, Image.Resampling.BILINEAR)
    if grain:
        noise = np.random.default_rng(10).integers(-grain, grain + 1, (L[1] // 2, L[0] // 2, 3), np.int16)
        noise = noise.repeat(2, axis=0).repeat(2, axis=1)
        picture = Image.fromarray((np.asarray(picture) + noise).clip(0, 255).astype(np.uint8))
    out = BytesIO()
    picture.save(out, 'BMP')
    return out.getvalue()


def averaged(picture, first, count, output):
    """`output` rows, each the mean of the source rows it covers, from `count` rows at `first`."""
    source = picture[first:first + count].astype(np.float32)
    out = np.empty((output,) + source.shape[1:], np.uint8)
    for row in range(output):
        low, high = row * count / output, (row + 1) * count / output
        rows = np.arange(int(low), min(int(np.ceil(high)), count))
        weights = np.minimum(rows + 1, high) - np.maximum(rows, low)
        out[row] = (np.tensordot(weights.astype(np.float32), source[rows], 1) / weights.sum()).round()
    return out


def _preview(jpeg):
    """The FPXR stream's preview JPEG, joined from the APP2 segments."""
    offset, stream = 2, b''
    while jpeg[offset + 1] != 0xda:
        length = int.from_bytes(jpeg[offset + 2:offset + 4], 'big')
        body = jpeg[offset + 4:offset + 2 + length]
        if jpeg[offset + 1] == 0xe2 and body[:7] == b'FPXR\0\0\x02':
            stream += body[13:]
        offset += 2 + length
    start = stream.find(b'\xff\xd8')
    assert start >= 0, 'no FPXR preview'
    return planes(stream[start:])


def _sizes(jpeg):
    """The JPEG's own size and the one its Exif names."""
    with Image.open(BytesIO(jpeg)) as image:
        exif = image.getexif().get_ifd(EXIF)
        return image.size, (exif.get(PIXEL_X), exif.get(PIXEL_Y))


@still_capture_inputs
@walkthrough('DESQUEEZE JPEG saves 6240x2776, and 6240x1536 at 65:24, on the X-S10', role='test')
def corrected_photograph(camera, guide):
    camera.board.native.set_scene_picture(bmp=_scene())
    guide.report['fixtures'].append(dict(
        description='A vertical ramp under slanted bands as the sensor picture', limits='A drawn picture.'))
    photographs = Photographs(camera, guide, nav)
    assert nav.mod_int(camera, 'shape_desqueeze_jpeg') == 1, 'DESQUEEZE JPEG starts ON'

    def take(what, height, *rows):
        photographs.choose(*rows)
        jpeg = photographs.take(what, mains=2 if what.endswith('+RAW') else 1)
        (camera.output / f'{what.replace(" ", "-").replace(":", "x")}.JPG').write_bytes(jpeg)
        sizes = _sizes(jpeg)
        assert sizes == ((L[0], height),) * 2, (what, sizes)
        return planes(jpeg), _preview(jpeg)

    def is_reduced(what, picture, reference, first, count, output):
        """The picture is the reference's rows averaged, not cut off."""
        reduced = distance(picture, averaged(reference, first, count, output))
        cut = distance(picture, reference[first:first + output])
        row = dict(photograph=what, over_averaged=round(reduced, 3), over_cut=round(cut, 3))
        guide.report.setdefault('desqueezed', []).append(row)
        print('DESQUEEZE JPEG', row, flush=True)
        assert reduced < 1.5 and cut > 4 * reduced, row

    photographs.start()
    off, off_preview = take('1.50X off', L[1], (SHAPE, 'DESQUEEZE', '1.50X'), (SHAPE, 'DESQUEEZE JPEG', 'OFF'))
    on, on_preview = take('1.50X', DESQUEEZED, (SHAPE, 'DESQUEEZE JPEG', 'ON'))
    crop, crop_preview = take('1.50X at 65:24', DESQUEEZED_CROP, ((), 'ASPECT RATIO', '65:24 TX-1 (XPAN)'))
    with_raw, _ = take('1.50X FINE+RAW', DESQUEEZED, ((), 'ASPECT RATIO', '3:2'), ((), 'IMAGE QUALITY', 'FINE+RAW'))
    raf = embedded_preview(photographs.file(guide.report['photos'][-1]['files'][0]['path'], '.RAF'))
    (camera.output / 'raf-preview.JPG').write_bytes(raf)

    with guide.step('The corrected photographs are the OFF photograph with its rows averaged'):
        is_reduced('1.50X', on, off, 0, L[1], DESQUEEZED)
        is_reduced('1.50X FINE+RAW', with_raw, off, 0, L[1], DESQUEEZED)
        is_reduced('1.50X at 65:24', crop, off, *CROP, DESQUEEZED_CROP)
    with guide.step('The RAF preview is the whole corrected picture'):
        preview = planes(raf)
        height, width = preview.shape[:2]
        small = np.asarray(Image.fromarray(on, 'YCbCr').resize((width, height), Image.Resampling.BOX))
        row = dict(size=(width, height), over_corrected=round(distance(preview, small), 3))
        guide.report['raf_preview'] = row
        print('RAF PREVIEW', row, flush=True)
        assert abs(height * L[0] - width * DESQUEEZED) <= 8 * L[0] and row['over_corrected'] < 3, row
    with guide.step('The previews are corrected as the photographs are'):
        assert off_preview.shape == PREVIEW[::-1] + (3,), off_preview.shape
        expected = np.empty_like(off_preview)
        expected[:] = BLACK
        top = (PREVIEW[1] - PREVIEW_DESQUEEZED) // 2
        expected[top:top + PREVIEW_DESQUEEZED] = averaged(off_preview, *PREVIEW_PICTURE, PREVIEW_DESQUEEZED)
        assert on_preview.shape == expected.shape and distance(on_preview, expected) < 1.5, (
            on_preview.shape, distance(on_preview, expected), on_preview[::40, 320].tolist())
        expected = averaged(off_preview, *PREVIEW_CROP, PREVIEW_DESQUEEZED_CROP)
        assert crop_preview.shape == expected.shape and distance(crop_preview, expected) < 1.5, (
            crop_preview.shape, crop_preview[::20, 320].tolist())
        guide.report['preview_levels'] = dict(off=off_preview[::40, 320].tolist(), on=on_preview[::40, 320].tolist())


@still_capture_inputs
@walkthrough('DESQUEEZE JPEG reduces a photograph once that the X-S10 encodes twice', role='test')
def photograph_encoded_twice(camera, guide):
    camera.board.native.set_scene_picture(bmp=_scene(GRAIN))
    guide.report['fixtures'].append(dict(
        description='A vertical ramp under slanted bands and strong colored grain as the sensor picture',
        limits='A drawn picture.'))
    photographs = Photographs(camera, guide, nav)

    def take(what, height, *rows):
        if rows:
            photographs.choose(*rows)
        jpeg = photographs.take(what)
        (camera.output / f'{what.replace(" ", "-")}.JPG').write_bytes(jpeg)
        row = dict(photograph=what, encodes=camera.word(ENCODES), bytes=len(jpeg), sizes=_sizes(jpeg))
        guide.report.setdefault('encoded_twice', []).append(row)
        print('DESQUEEZE JPEG', row, flush=True)
        assert row['encodes'] > 1, ('stock accepted the first encode', row)
        assert row['sizes'] == ((L[0], height),) * 2, row
        return planes(jpeg)

    photographs.start()
    off = take('grain 1.50X off', L[1], (SHAPE, 'DESQUEEZE', '1.50X'), (SHAPE, 'DESQUEEZE JPEG', 'OFF'))
    on = take('grain 1.50X', DESQUEEZED, (SHAPE, 'DESQUEEZE JPEG', 'ON'))
    again = take('grain 1.50X again', DESQUEEZED)
    with guide.step('The corrected photographs are the OFF photograph with its rows averaged'):
        expected, cut = averaged(off, 0, L[1], DESQUEEZED), off[:DESQUEEZED]
        for what, picture in (('first', on), ('second', again)):
            row = dict(photograph=what, over_averaged=round(distance(picture, expected), 3),
                       over_cut=round(distance(picture, cut), 3))
            guide.report.setdefault('desqueezed', []).append(row)
            print('DESQUEEZE JPEG', row, flush=True)
            assert row['over_averaged'] < 6 and row['over_cut'] > 4 * row['over_averaged'], row
