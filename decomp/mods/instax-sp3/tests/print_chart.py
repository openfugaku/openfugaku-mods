"""A photo whose print shows crop, orientation, color order and edges at a glance.

    python -m decomp.mods.instax-sp3.tests.print_chart OUT.JPG [--size 4896x3264]

The center square, which is what an 800 x 800 print holds, has a frame in four
colors (TOP red, RIGHT green, BOTTOM blue, LEFT yellow), a second black frame
5 % further in, corner numbers 1 to 4 clockwise from the top left, labeled
color patches and a gray ramp. The bands left and right of the square are
magenta and cyan and must not print. `problems` reads the same marks back from
a received print.
"""
import argparse
import io
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

FRAME = dict(top=(220, 30, 30), right=(30, 170, 30), bottom=(30, 30, 220), left=(230, 210, 20))
OUTSIDE = dict(left=(255, 0, 255), right=(0, 255, 255))
PATCHES = (('R', (220, 30, 30)), ('G', (30, 170, 30)), ('B', (30, 30, 220)), ('W', (255, 255, 255)), ('K', (0, 0, 0)))
PAPER = (200, 200, 200)
FRAME_WIDTH, INNER_INSET, INNER_WIDTH = 0.012, 0.05, 0.006
PATCH_TOP, PATCH_BOTTOM, PATCH_LEFT, PATCH_STEP, PATCH_WIDTH = 0.40, 0.54, 0.12, 0.156, 0.13
RAMP_TOP, RAMP_BOTTOM, RAMP_LEFT, RAMP_RIGHT, RAMP_STEPS = 0.62, 0.74, 0.12, 0.88, 11


def chart(width, height):
    side = min(width, height)
    left, top = (width - side) // 2, (height - side) // 2
    image = Image.new('RGB', (width, height), OUTSIDE['right'])
    draw = ImageDraw.Draw(image)
    draw.rectangle([0, 0, width // 2, height], fill=OUTSIDE['left'])

    def box(x0, y0, x1, y1, **style):
        draw.rectangle([left + round(x0 * side), top + round(y0 * side),
                        left + round(x1 * side) - 1, top + round(y1 * side) - 1], **style)

    def text(x, y, words, size):
        font = ImageFont.load_default(size=round(size * side))
        draw.text((left + round(x * side), top + round(y * side)), words, fill=(0, 0, 0), font=font, anchor='mm')

    box(0, 0, 1, 1, fill=PAPER)
    box(0, 0, FRAME_WIDTH, 1, fill=FRAME['left'])
    box(1 - FRAME_WIDTH, 0, 1, 1, fill=FRAME['right'])
    box(0, 0, 1, FRAME_WIDTH, fill=FRAME['top'])
    box(0, 1 - FRAME_WIDTH, 1, 1, fill=FRAME['bottom'])
    box(INNER_INSET, INNER_INSET, 1 - INNER_INSET, 1 - INNER_INSET, outline=(0, 0, 0), width=round(INNER_WIDTH * side))
    draw.polygon([(left + round(x * side), top + round(y * side)) for x, y in ((0.5, 0.08), (0.44, 0.17), (0.56, 0.17))],
                 fill=(0, 0, 0))
    text(0.5, 0.25, 'TOP', 0.11)
    for number, (x, y) in enumerate(((0.12, 0.12), (0.88, 0.12), (0.88, 0.88), (0.12, 0.88)), 1):
        text(x, y, str(number), 0.09)
    for index, (label, color) in enumerate(PATCHES):
        x = PATCH_LEFT + index * PATCH_STEP
        box(x, PATCH_TOP, x + PATCH_WIDTH, PATCH_BOTTOM, fill=color, outline=(0, 0, 0), width=round(0.002 * side))
        text(x + PATCH_WIDTH / 2, PATCH_TOP - 0.035, label, 0.05)
    step = (RAMP_RIGHT - RAMP_LEFT) / RAMP_STEPS
    for index in range(RAMP_STEPS):
        level = round(255 * index / (RAMP_STEPS - 1))
        box(RAMP_LEFT + index * step, RAMP_TOP, RAMP_LEFT + (index + 1) * step, RAMP_BOTTOM, fill=(level,) * 3)
    text(0.5, 0.80, 'instax SHARE SP-3  800 x 800', 0.04)
    return image


def upright(exif):
    """The Exif block with its Orientation set to 1, in place: the chart is stored upright."""
    assert exif[:6] == b'Exif\0\0' and exif[6:10] in (b'II*\0', b'MM\0*'), 'an Exif block'
    order = '<' if exif[6:8] == b'II' else '>'
    tiff = bytearray(exif[6:])
    first = int.from_bytes(tiff[4:8], 'little' if order == '<' else 'big')
    count = int.from_bytes(tiff[first:first + 2], 'little' if order == '<' else 'big')
    for entry in range(first + 2, first + 2 + 12 * count, 12):
        if int.from_bytes(tiff[entry:entry + 2], 'little' if order == '<' else 'big') == 0x0112:
            tiff[entry + 8:entry + 10] = (1).to_bytes(2, 'little' if order == '<' else 'big')
    return exif[:6] + bytes(tiff)


def jpeg(image, like=None):
    """A baseline 4:2:2 JPEG with a restart marker every 4 blocks, as the cameras write.

    Stock prints only its own photos, so `like`, a photo from the same body,
    lends the chart its Exif block (maker notes and thumbnail included).
    """
    data = io.BytesIO()
    exif = upright(Image.open(io.BytesIO(like)).info['exif']) if like else None
    image.save(data, 'JPEG', quality=92, subsampling=1, restart_marker_blocks=4, **(dict(exif=exif) if exif else {}))
    made = data.getvalue()
    if exif and made[2:4] == b'\xff\xe0':
        # A camera photo has its Exif block first, with no JFIF header before it.
        made = made[:2] + made[4 + int.from_bytes(made[4:6], 'big'):]
    return made


def _mean(pixels, x0, y0, x1, y1):
    side = pixels.shape[0]
    return pixels[round(y0 * side):round(y1 * side), round(x0 * side):round(x1 * side)].reshape(-1, 3).mean(axis=0)


def problems(print_image, tolerance=45):
    """What a square print of the chart gets wrong; empty when it is right."""
    pixels = np.asarray(print_image.convert('RGB'), float)
    found = []

    def expect(name, got, wanted):
        if np.abs(got - np.asarray(wanted, float)).max() > tolerance:
            found.append(f'{name}: {[round(value) for value in got]} is not {list(wanted)}')

    edge = FRAME_WIDTH * 0.25, FRAME_WIDTH * 0.75
    expect('top edge', _mean(pixels, 0.2, edge[0], 0.8, edge[1]), FRAME['top'])
    expect('bottom edge', _mean(pixels, 0.2, 1 - edge[1], 0.8, 1 - edge[0]), FRAME['bottom'])
    expect('left edge', _mean(pixels, edge[0], 0.2, edge[1], 0.8), FRAME['left'])
    expect('right edge', _mean(pixels, 1 - edge[1], 0.2, 1 - edge[0], 0.8), FRAME['right'])
    expect('paper', _mean(pixels, 0.02, 0.3, 0.04, 0.7), PAPER)
    for index, (label, color) in enumerate(PATCHES):
        x = PATCH_LEFT + index * PATCH_STEP
        expect(f'patch {label}', _mean(pixels, x + 0.03, PATCH_TOP + 0.03, x + PATCH_WIDTH - 0.03, PATCH_BOTTOM - 0.03), color)
    step = (RAMP_RIGHT - RAMP_LEFT) / RAMP_STEPS
    ramp = [_mean(pixels, RAMP_LEFT + (index + 0.25) * step, RAMP_TOP + 0.02, RAMP_LEFT + (index + 0.75) * step,
                  RAMP_BOTTOM - 0.02) for index in range(RAMP_STEPS)]
    for index, level in enumerate(ramp):
        expect(f'gray step {index}', level, (round(255 * index / (RAMP_STEPS - 1)),) * 3)
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('out', type=Path)
    parser.add_argument('--size', default='4896x3264')
    parser.add_argument('--like', type=Path, help="a photo from the body that will print the chart")
    args = parser.parse_args()
    width, height = map(int, args.size.split('x'))
    args.out.write_bytes(jpeg(chart(width, height), args.like.read_bytes() if args.like else None))


if __name__ == '__main__':
    main()
