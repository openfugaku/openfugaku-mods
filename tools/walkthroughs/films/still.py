"""Independent sampled still-film oracle over the ISP's latched RAW input."""
import numpy as np

from emulator import film_stage
from emulator.display import render_rgb


def jpeg_source_points(registers, warp, x, y):
    """Locate luma and shared chroma in the still raster from JPEG START words."""
    if warp is None:
        return x, x & ~1, y
    pitch = 2*registers[0xfff40048]
    assert 2*warp[0xfff65014] == pitch
    offset = (warp[0xfff65010] & 0x3fffffff) - (registers[0xfff40058] & 0x3fffffff)
    assert offset >= 0
    top, left = divmod(offset, pitch)
    assert left % 4 == 0
    left //= 2
    shift = warp[0xfff65034]
    assert shift in (0, 1, 2)
    step = 1 << shift
    def axis(values, index):
        limit = (warp[0xfff65050] >> (16*index)) & 65535
        center = (warp[0xfff65054] >> (16*index)) & 65535
        scale = warp[0xfff65038+4*index] & 65535
        return ((limit*4096 + (2*values-center)*scale*step)//(8192*step))*step
    luma = axis(x, 0)+left
    chroma = (axis(x & ~1, 0) & ~1)+left
    rows = axis(y, 1)+top
    width, height = registers[0xfff40038] >> 16, registers[0xfff40038] & 65535
    assert luma.min() >= 0 and luma.max() < width
    assert chroma.min() >= 0 and chroma.max()+1 < width
    assert rows.min() >= 0 and rows.max() < height
    return luma, chroma, rows


def sampled_scene(raw_bytes, registers, cfa, words, *, columns=192, rows=128,
                  sample_scale=1, x_phase=0, y_phase=0, row_alignment=1, warp=None, hue=True, table=None):
    """Evaluate adjacent pixel pairs at fixed positions across the saved image.

    Read the input retained at START, before later allocations can reuse its
    RAM. No output DMA or device renderer supplies the expected film pixels.
    Odd pixels share their even neighbor's packed chroma. row_alignment
    anchors vertical samples to the caller's decoded block grid. hue=False
    leaves out the still hue stage. `table` maps the packed Y0 Y1 Cb Cr plane
    through a later still pass before it is rendered.
    """
    r = registers
    source_width = (r[0xfff40064] >> 16) + 1
    source_height = (r[0xfff40064] & 65535) + 1
    width, height = r[0xfff40038] >> 16, r[0xfff40038] & 65535
    packed12 = bool(r[0xfff40008] & 0x100)
    pitch = r[0xfff40044] * (3 if packed12 else 4) // 2
    assert len(raw_bytes) == pitch * source_height
    assert source_width >= width and source_height >= height
    left, top = (source_width-width)//2, (source_height-height)//2
    if warp is not None:
        width, height = (warp[0xfff65054] & 65535)+1, (warp[0xfff65054] >> 16)+1
    assert sample_scale in (1, 2, 4)
    assert 0 <= x_phase < max(2, sample_scale) and 0 <= y_phase < max(2, sample_scale)
    x = (((2*np.arange(columns)+1)*width//(2*columns)//sample_scale*sample_scale) & ~1) + x_phase
    alignment = max(sample_scale, row_alignment)
    y = (2*np.arange(rows)+1)*height//(2*rows)//alignment*alignment + y_phase
    luma_x, chroma_x, source_y = jpeg_source_points(r, warp, x, y)
    # A warped odd luma sample can cross its destination pair's source chroma.
    pairs = np.stack((luma_x & ~1, (luma_x & ~1)+1, chroma_x, chroma_x+1), axis=1)
    xx, yy = np.meshgrid(pairs.ravel()+left, source_y+top)
    tile = np.asarray(cfa).reshape(6, 6)
    nearest = np.empty((6, 6, 3, 2), dtype=int)
    for py in range(6):
        for px in range(6):
            for color in range(3):
                _, dy, dx = min((dy*dy+dx*dx, dy, dx)
                    for dy in range(-3, 4) for dx in range(-3, 4)
                    if tile[(py+dy)%6, (px+dx)%6] == color)
                nearest[py, px, color] = (dy, dx)
    offsets = nearest[yy%6, xx%6]
    sx, sy = xx[:, :, None]+offsets[:, :, :, 1], yy[:, :, None]+offsets[:, :, :, 0]
    assert sx.min() >= 0 and sx.max() < source_width and sy.min() >= 0 and sy.max() < source_height
    raw = np.frombuffer(raw_bytes, dtype=np.uint8)
    addresses = sy*pitch + sx*(3 if packed12 else 4)//2
    values = raw[addresses].astype(np.int64) | (raw[addresses+1].astype(np.int64) << 8)
    if packed12:
        # Stored U12 samples enter still color in the U14 domain (X30 1.03
        # programs black 0x400 for RAW stored with black 256).
        values = np.where(sx%2, values >> 4, values & 4095) << 2
    black = [v for a in range(0xfff38004, 0xfff38014, 4)
             for v in (r[a] >> 16 & 8191, r[a] & 8191)]
    assert len(set(black)) == 1
    gains = np.array([r[0xfff38054] >> 16 & 32767, r[0xfff38054] & 32767,
                      r[0xfff38058] >> 16 & 32767], dtype=np.int64)
    exposure = r[0xfff38058] & 4095
    values = np.maximum(values-black[0], 0)*gains*exposure >> 16
    if r[0xfff38000] & 0x10:
        center, control = r[0xfff38014], r[0xfff38018]
        mode, flags = control >> 24 & 63, control >> 16 & 63
        assert mode == flags and mode in (1, 2)
        points = np.array([v for a in range(0xfff3801c, 0xfff38054, 4)
                           for v in (r[a] >> 16, r[a] & 65535)], dtype=np.int64)
        radius = (sx-(center >> 16))**2 + (sy-(center & 65535))**2
        index = (np.maximum((radius*(control & 8191) << (mode+flags))-(1 << 21), 0) >> 20).clip(0, 9*1024)
        segment, t = np.minimum(index//1024, 8), index%1024
        t = np.where(index == 9*1024, 1024, t)
        u = 1024-t
        a, b, c, d = (points[3*segment+i] for i in range(4))
        shading = (u**3*a+3*u*u*t*b+3*u*t*t*c+t**3*d) >> 30
        values = values*shading >> 11
    values = values.clip(0, 16383)
    still = {a - film_stage.STILL_BASE: v for a, v in r.items() if a >= film_stage.STILL_BASE}
    luma, cb, cr = film_stage.develop(words, values, film_stage.hue_stage(still) if hue else None,
                                      film_stage.toning(still))
    encoded = film_stage.pack_yycbcr(luma, cb.astype(float)-128, cr.astype(float)-128)
    if table is not None:
        encoded = table(np.frombuffer(encoded, dtype=np.uint8).reshape(rows, 2*columns, 4)).tobytes()
    packed = np.frombuffer(encoded, dtype=np.uint8).reshape(rows, columns, 2, 4)
    luma = np.take_along_axis(packed[:, :, 0, :2],
        np.broadcast_to((luma_x & 1)[None, :, None], (rows, columns, 1)), axis=2)
    selected = np.concatenate((luma, luma, packed[:, :, 1, 2:]), axis=2).tobytes()
    pixels = render_rgb(selected, columns*2, rows, packing='yycbcr', matrix='bt601-full')[:, ::2]
    return pixels, x, y, dict(source_dimensions=[source_width, source_height], dimensions=[width, height],
        sample_dimensions=[columns, rows], packing='packed12' if packed12 else 'u16',
        warp=None if warp is None else {hex(address): value for address, value in warp.items()})
