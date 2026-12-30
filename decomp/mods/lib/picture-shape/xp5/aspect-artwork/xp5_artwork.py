"""Host-generated kind 1 artwork for the X-E5 aspect ratio and size menus."""

from dataclasses import dataclass
from pathlib import Path
import struct

from decomp.mods.lib.menu_stock_choices.image_size_xt3.size_badges import LETTERS, plate
from tools.gvff import GVFF, Paint
from tools.gvff_from_svg import compile_svg, keyed_icon, PLATE_KEY


ICONS = Path(__file__).with_name('icons')
RATIOS = ('65_24', '7_6')


@dataclass(frozen=True)
class Layout:
    name: str
    size: tuple[int, int]
    plate_box: tuple[int, int, int, int] | None
    ratio_boxes: tuple[tuple[int, int, int, int], tuple[int, int, int, int]]


# Ink boxes in top-left cell coordinates, before the 0.75-unit outline.
# The long ratio has the same height as the short one and tighter spacing.
LAYOUTS = (
    Layout('fn_aspect_ratio', (36, 36), None,
           ((2, 8, 34, 28), (5, 8, 31, 28))),
    Layout('fn_image_size', (72, 36), (2, 5, 34, 31),
           ((37, 7, 70, 29), (40, 7, 67, 29))),
    Layout('q_image_size', (80, 48), (2, 3, 36, 45),
           ((38, 8, 78, 40), (43, 8, 75, 40))),
    Layout('row_image_size', (150, 42), (1, 2, 48, 40),
           ((53, 5, 106, 37), (56, 5, 97, 37))),
)


def _place(points, size, box):
    width, height = size
    left, top, right, bottom = box
    sx, sy = (right - left) / width, (bottom - top) / height
    return [coord for x, y in points for coord in (left + sx * x, -top - sy * y)]


def _coordinates(path, size, box):
    x = path.coordinates[::2]
    y = path.coordinates[1::2]
    return _place(zip(x, (size[1] - value for value in y)), size, box)


def _picture(source, layout, ratio_box, badge):
    width, height = layout.size
    background, ink = source.paths
    background = background.with_geometry(
        background.segments, _coordinates(background, source.size, (0, 0, width, height)))
    segments = ink.segments
    coordinates = _coordinates(ink, source.size, ratio_box)
    if badge is not None:
        badge_segments, badge_points, badge_size = badge
        segments = badge_segments + segments
        coordinates = _place(badge_points, badge_size, layout.plate_box) + coordinates
    ink = ink.with_geometry(segments, coordinates)

    # The plate and ratio share one even-odd path and the same ink/outline keys.
    header = bytearray(source.header)
    struct.pack_into('<I', header, 0x20, 0)
    struct.pack_into('<4f', header, 0x28, 0, 0, width, -height)
    paints = source.paints.copy()
    if badge is None:
        # The standalone Fn ratio strip has a transparent background key.
        words = paints[PLATE_KEY].words.copy()
        words[5] = 0
        paints[PLATE_KEY] = Paint(words)
    return GVFF(bytes(header), [], paints, [background, ink]).serialize()


def pictures() -> list[tuple[str, int, int, bytes]]:
    """Return (name, width, height, GVFF bytes) in native surface and option order."""
    ratios = [keyed_icon(compile_svg(ICONS / f'xp5_{ratio}.svg')) for ratio in RATIOS]
    badges = {letter: plate(letter) for letter in LETTERS}
    result = []
    for layout in LAYOUTS:
        letters = ('',) if layout.plate_box is None else LETTERS
        for letter in letters:
            for ratio, source, box in zip(RATIOS, ratios, layout.ratio_boxes, strict=True):
                name = '_'.join(part for part in (layout.name, letter, ratio) if part)
                blob = _picture(source, layout, box, badges.get(letter))
                result.append((name, *layout.size, blob))
    return result
