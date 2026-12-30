"""A status icon as the levels lib/stock-display/xp4/status-icon draws (fm_stock_display_status.h)."""
from pathlib import Path

ICON_SIZE = 36                                      # layout pixels, as on the other bodies


def icon_levels(svg):
    """The artwork as ICON_SIZE x ICON_SIZE levels: 0 clear, 1..7 the black outline's coverage, 8..15 black to white
    under the fill. The outline is the drawing grown by one pixel, as stock letters its live-view text."""
    from PIL import Image, ImageFilter
    from tools.gvff import render
    from tools.gvff_from_svg import compile_svg
    scale = 8
    mask = render(compile_svg(Path(svg)), scale=16, background=(0, 0, 0, 0)).getchannel('A')
    fine = mask.resize((ICON_SIZE*scale, ICON_SIZE*scale), Image.BOX)
    fill = fine.resize((ICON_SIZE, ICON_SIZE), Image.BOX).tobytes()
    grown = fine.filter(ImageFilter.MaxFilter(2*scale + 1))
    outline = grown.resize((ICON_SIZE, ICON_SIZE), Image.BOX).tobytes()
    return [8 + round(f*7/255) if f >= 16 else round(o*7/255) for f, o in zip(fill, outline)]


def packed_levels(svg):
    """Two levels a byte, the left one low."""
    levels = icon_levels(svg)
    return bytes(low | high << 4 for low, high in zip(levels[::2], levels[1::2]))
