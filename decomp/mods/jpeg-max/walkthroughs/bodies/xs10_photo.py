"""X-S10 3.11: ULTRAFINE and ULTRAFINE+RAW in the photograph.

The sensor sees fine colored grain, which makes the all-ones JPEG larger than the room stock keeps for a FINE one, so
the photograph also needs the mod's larger allocation. Photographs in one session: FINE, ULTRAFINE, FINE+RAW,
ULTRAFINE+RAW and FINE again.

What an ULTRAFINE photograph should hold does not come from the mod. The guide reads the picture the camera gave its
JPEG encoder (the plane the main encode's channel names) and compresses it on the host with libjpeg and quantization
tables of ones: the photograph must be that JPEG within the two encoders' rounding, in its pixels and its size, and
nearer to the plane than the FINE photograph is. The stock tables are computed from the coefficients in the firmware
with stock's rule (clamp((scale * coefficient) >> 10, 1, 255)), and every FINE photograph, thumbnail, preview and RAF
preview must hold one of those tables."""
from io import BytesIO
import struct

import numpy as np
from PIL import Image

from decomp.mods.jpeg_max.inspect_jpeg import embedded_preview, is_all_ones, quantization_tables
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, distance, planes, unpacked

WIDTH, HEIGHT = 6240, 4160
FINE_ROOM = 0x12d3000               # stock's size table (0x0171b73c): L, FINE, 3:2
ULTRAFINE_ROOM = 33_786_368         # the mod's allocation, lib/encoder's JPEG_ULTRA_FINE_FILE_BYTES
# 64 coefficients each, in the firmware image: luma, chroma and the alternate chroma.
LUMA, CHROMAS = 0x0265c168, (0x0265c0e8, 0x0265c128)
SCALES = range(1, 2049)
SOS, DQT = 0xda, 0xdb
TRACE, TRACE_WORDS = 16, 10         # jpeg_max_trace: struct FM_UltrafineAttempt
# Levels. At 10 the all-ones JPEG passes the first attempt's threshold (0.855 of the mod's allocation, 28.9 MB) and
# stock's retry encodes with larger tables.
GRAIN = 4


def _scene():
    """A BMP of gradients under colored grain two pixels wide."""
    y, x = np.mgrid[0:HEIGHT, 0:WIDTH]
    picture = np.stack((x * 120 // WIDTH + 60, y * 120 // HEIGHT + 60, 180 - x * 120 // WIDTH), -1).astype(np.int16)
    grain = np.random.default_rng(10).integers(-GRAIN, GRAIN + 1, (HEIGHT // 2, WIDTH // 2, 3), np.int16)
    picture += grain.repeat(2, axis=0).repeat(2, axis=1)
    out = BytesIO()
    Image.fromarray(picture.clip(0, 255).astype(np.uint8)).save(out, 'BMP')
    return out.getvalue()


def _embedded_tables(data):
    """The quantization tables of the pictures inside the header (thumbnail, preview), in file order: their DQT
    segments lie in the APP segments before the main scan."""
    offset, found = 2, []
    while data[offset + 1] != SOS:
        marker, length = data[offset + 1], int.from_bytes(data[offset + 2:offset + 4], 'big')
        assert data[offset] == 0xff, hex(offset)
        segment = data[offset + 4:offset + 2 + length]
        if 0xe0 <= marker <= 0xef:
            at = segment.find(bytes((0xff, DQT)))
            while at >= 0:
                size = int.from_bytes(segment[at + 2:at + 4], 'big')
                body, tables = segment[at + 4:at + 2 + size], {}
                while body:
                    assert body[0] >> 4 == 0, 'a 16-bit quantization table'
                    tables[body[0] & 15], body = tuple(body[1:65]), body[65:]
                found.append(tables)
                at = segment.find(bytes((0xff, DQT)), at + 2 + size)
        offset += 2 + length
    return found


def _stock_tables(camera):
    """Every {0: luma, 1: chroma} stock's rule makes of the firmware's coefficients, by its sorted values."""
    def scaled(address, scale):
        return tuple(sorted(max(1, min(255, scale * value >> 10)) for value in camera.read(address, 64)))
    return {(scaled(LUMA, scale), scaled(chroma, scale)) for scale in SCALES for chroma in CHROMAS}


def _encodes(camera, since):
    """The table builds the mod saw after build `since`: kind, width, height, scale, changed, source plane."""
    base, found = camera.mod_address('jpeg_max_trace'), []
    for n in range(since, nav.mod_int(camera, 'jpeg_max_trace_count')):
        words = struct.unpack(f'<{TRACE_WORDS}I', camera.read(base + 4 * TRACE_WORDS * (n % TRACE), 4 * TRACE_WORDS))
        found.append((words[0], words[3], words[4], words[5], words[7] >> 8, hex(camera.word(words[8] + 24))))
    return found


def _encoder_input(camera):
    """Y, Cb, Cr of the plane the last changed encode compressed (channel: pitch, x, y, width, height, -, source)."""
    base, count = camera.mod_address('jpeg_max_trace'), nav.mod_int(camera, 'jpeg_max_trace_count')
    for n in range(count - 1, max(count - TRACE, 0) - 1, -1):
        words = struct.unpack(f'<{TRACE_WORDS}I', camera.read(base + 4 * TRACE_WORDS * (n % TRACE), 4 * TRACE_WORDS))
        if words[7] >> 8:
            break
    else:
        raise AssertionError('no encode was changed')
    pitch, x, y, width, height, _, source = struct.unpack('<7I', camera.read(words[8], 28))
    assert (width, height) == (WIDTH, HEIGHT) and pitch >= x + width, (pitch, x, y, width, height)
    stride, start = 2 * pitch, source + 2 * pitch * y
    data = b''.join(camera.read(start + stride * row, stride * min(256, height - row)) for row in range(0, height, 256))
    rows = np.frombuffer(data, np.uint8).reshape(height, stride)[:, 2 * x:2 * (x + width)]
    return unpacked(rows.reshape(height, width // 2, 4))


def _luma_distance(one, other):
    """The mean difference of two pictures' Y: libjpeg smooths the halved chroma when it decodes, the plane has not."""
    return float(np.abs(one[..., 0].astype(np.int16) - other[..., 0]).mean())


def _host_jpeg(plane):
    out = BytesIO()
    Image.fromarray(plane, 'YCbCr').save(out, 'JPEG', qtables=[[1] * 64] * 2, subsampling='4:2:2')
    return out.getvalue()


@still_capture_inputs
@walkthrough('Take ULTRAFINE and ULTRAFINE+RAW photographs on the X-S10', role='test')
def ultrafine_photograph(camera, guide):
    camera.board.native.set_scene_picture(bmp=_scene())
    guide.report['fixtures'].append(dict(
        description='Gradients under colored grain as the sensor picture', limits='A drawn picture.'))
    photographs, stock_tables = Photographs(camera, guide, nav), _stock_tables(camera)

    def take(quality):
        """The JPEG, its main tables, the tables inside its header, and with RAW the RAF's preview tables."""
        photographs.choose(((), 'IMAGE QUALITY', quality))
        traced = nav.mod_int(camera, 'jpeg_max_trace_count')
        jpeg = photographs.take(quality, mains=2 if quality.endswith('+RAW') else 1)
        with Image.open(BytesIO(jpeg)) as image:
            assert image.size == (WIDTH, HEIGHT), image.size
            main = quantization_tables(image)
        inside = _embedded_tables(jpeg)
        assert len(inside) == 2, len(inside)
        row = dict(quality=quality, bytes=len(jpeg), luma_max=max(main[0]), chroma_max=max(main[1]))
        if quality.endswith('+RAW'):
            path = guide.report['photos'][-1]['files'][0]['path']
            with Image.open(BytesIO(embedded_preview(photographs.file(path, '.RAF')))) as preview:
                inside.append(quantization_tables(preview))
                row['raf_preview'] = preview.size
        row['encodes'] = _encodes(camera, traced)
        guide.report.setdefault('ultrafine', []).append(row)
        print('ULTRAFINE', row, flush=True)
        return jpeg, main, inside

    def stock(tables):
        return (tuple(sorted(tables[0])), tuple(sorted(tables[1]))) in stock_tables

    photographs.start()
    fine, fine_tables, fine_inside = take('FINE')
    ultra, ultra_tables, ultra_inside = take('ULTRAFINE')
    plane = _encoder_input(camera)
    _, raw_tables, raw_inside = take('FINE+RAW')
    ultra_raw, ultra_raw_tables, ultra_raw_inside = take('ULTRAFINE+RAW')
    _, again_tables, again_inside = take('FINE')

    with guide.step('ULTRAFINE photographs have quantization tables of ones, FINE ones have stock tables'):
        assert is_all_ones(ultra_tables) and is_all_ones(ultra_raw_tables), (ultra_tables, ultra_raw_tables)
        for tables in (fine_tables, raw_tables, again_tables, *fine_inside, *ultra_inside, *raw_inside,
                       *ultra_raw_inside, *again_inside):
            assert stock(tables) and not is_all_ones(tables), tables
    with guide.step('The ULTRAFINE photograph needed more room than stock keeps, and has it'):
        for jpeg in (ultra, ultra_raw):
            assert len(fine) < FINE_ROOM < len(jpeg) <= ULTRAFINE_ROOM, (len(fine), len(jpeg))
    with guide.step('The ULTRAFINE photograph is the encoder input compressed with tables of ones'):
        host = _host_jpeg(plane)
        expected, camera_ultra, camera_fine = planes(host), planes(ultra), planes(fine)
        row = dict(ultrafine_over_host=round(distance(camera_ultra, expected), 4),
                   ultrafine_over_input=round(_luma_distance(camera_ultra, plane), 4),
                   fine_over_ultrafine=round(distance(camera_fine, camera_ultra), 4),
                   bytes=len(ultra), host_bytes=len(host))
        guide.report['ultrafine_reference'] = row
        print('ULTRAFINE REFERENCE', row, flush=True)
        assert row['ultrafine_over_host'] < 0.5 and row['ultrafine_over_input'] < 0.5, row
        assert row['fine_over_ultrafine'] > 4 * row['ultrafine_over_input'], row
        assert abs(len(ultra) - len(host)) < 0.02 * len(host), row
