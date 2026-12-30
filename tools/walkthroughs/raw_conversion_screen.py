"""RAW CONVERSION's info area, left of its list: stock draws nothing there while
the list is open and, while a picker is open, the picked choice's name under
the preview. A row value that wraps off the list's right edge lands here
clipped; a name that loses stock's outlined white reads black on the panel.
Where Focalized UI owns the display (its RAW CONVERSION page on a
Focalized-only body: X70, X-E2), stock draws neither the info area nor its
list, so there is no stock screen to measure."""
import numpy as np
from PIL import Image

# LCD pixels (720x480): the info area left of the list and, while a picker
# is open, left of the picker (x=565), the preview and the page-back arrow.
AREA = (0, 72, 245, 404)
PICKER_RIGHT = 560
# The screen's black margin and the panel, either side of the panel's frame
# line (x=23..25).
STRIPS = ((0, 23), (26, None))
PREVIEW = (60, 180, 228, 300)
ARROW = (20, 222, 48, 258)
# The list's label column.
LIST = (250, 690)
# A drawn glyph pixel differs from the panel by this much in some channel.
INK = 24
GLYPHS = 40
# WCAG 2 contrast for large text; stock starts a name at LCD x=46, inside the
# panel's frame.
MIN_RATIO = 3.0
EDGE = 30


def _linear(channel):
    c = channel / 255.0
    return np.where(c <= .03928, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def luminance(rgb):
    lin = _linear(np.asarray(rgb, dtype=float))
    return lin[..., 0] * .2126 + lin[..., 1] * .7152 + lin[..., 2] * .0722


def ratio(a, b):
    hi, lo = max(a, b), min(a, b)
    return (hi + .05) / (lo + .05)


def selected_row(pixels):
    """The list's selected row band (y0, y1): the rows whose list column is
    mostly the selection plate's white."""
    column = pixels[AREA[1]:AREA[3], LIST[0]:LIST[1]].astype(int)
    rows = np.nonzero((column.min(axis=2) > 200).mean(axis=1) > .5)[0]
    assert len(rows), 'RAW CONVERSION shows no selected row'
    return int(rows.min()) + AREA[1], int(rows.max()) + AREA[1] + 1


def info_text(pixels, band=None, right=AREA[2]):
    """Text drawn in the info area up to x=`right`, or in its rows `band`
    (y0, y1): None, or (x0, y0, x1, y1, panel rgb, contrast ratio of the
    glyphs' core against the panel). The screen's black margin and the panel
    are measured apart."""
    found = []
    for strip in STRIPS:
        x0, y0, x1, y1 = strip[0], AREA[1], strip[1] or right, AREA[3]
        area = pixels[y0:y1, x0:x1].astype(int)
        mask = np.ones(area.shape[:2], bool)
        for bx0, by0, bx1, by1 in (PREVIEW, ARROW):
            mask[max(by0 - y0, 0):max(by1 - y0, 0), max(bx0 - x0, 0):max(bx1 - x0, 0)] = False
        if band:
            mask[:max(band[0] - y0, 0)] = mask[max(band[1] - y0, 0):] = False
        if not mask.any():
            continue
        colors, counts = np.unique(area[mask], axis=0, return_counts=True)
        panel = colors[counts.argmax()]
        ink = mask & (np.abs(area - panel).max(axis=2) > INK)
        if ink.sum() < GLYPHS:
            continue
        ys, xs = np.nonzero(ink)
        glyph = luminance(area[ink])
        panel_luminance = float(luminance(panel))
        # The glyphs' core: the tenth of ink farthest from the panel (outlined
        # stock text carries a dark rim; its white core is what reads).
        far = np.abs(glyph - panel_luminance)
        core = float(np.median(glyph[far >= np.percentile(far, 90)]))
        found.append((int(xs.min()) + x0, int(ys.min()) + y0, int(xs.max()) + x0 + 1, int(ys.max()) + y0 + 1,
                      tuple(int(v) for v in panel), round(ratio(core, panel_luminance), 2)))
    if not found:
        return None
    # Both strips' text as one box, at the lower contrast.
    return (min(f[0] for f in found), min(f[1] for f in found), max(f[2] for f in found),
            max(f[3] for f in found), found[-1][4], min(f[5] for f in found))


def stock_drawn(camera):
    """Stock draws RAW CONVERSION: Focalized UI does not own the display."""
    display = getattr(camera, 'focalized_ui_display', None)
    return display is None or not display.owns_display(camera.board)


def _pixels(camera, guide):
    screenshot = camera.output / guide.report['steps'][-1]['screenshot']
    return np.asarray(Image.open(screenshot).convert('RGB'))


def check_list(camera, guide, selected=False):
    """The list open: no row value drawn left of the list (with `selected`,
    left of its selected row only)."""
    if not stock_drawn(camera):
        guide.report.setdefault('raw_conversion_info', []).append(dict(screen='list', owner='focalized'))
        return
    pixels = _pixels(camera, guide)
    found = info_text(pixels, selected_row(pixels) if selected else None)
    guide.report.setdefault('raw_conversion_info', []).append(dict(screen='list', text=found))
    assert found is None, ('RAW CONVERSION draws text left of its list', found)


def check_picker(camera, guide):
    """A picker open: the picked choice's name, whole and at least 3:1 (None where stock does not draw it)."""
    if not stock_drawn(camera):
        guide.report.setdefault('raw_conversion_info', []).append(dict(screen='picker', owner='focalized'))
        return None
    found = info_text(_pixels(camera, guide), right=PICKER_RIGHT)
    guide.report.setdefault('raw_conversion_info', []).append(dict(screen='picker', text=found))
    assert found, 'RAW CONVERSION shows no choice name under the preview'
    assert found[0] >= EDGE, ('Choice name clipped at the panel edge', found)
    assert found[5] >= MIN_RATIO, ('Choice name unreadable on the panel', found)
    return found
