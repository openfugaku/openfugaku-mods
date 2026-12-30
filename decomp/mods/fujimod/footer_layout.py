"""Global build overlay geometry, in LCD pixels (OSD native).

The two detail lines occupy 38 pixels including descenders. They sit within
rows 432..479 of the help bar with 5 pixels above and below, and the same
5-pixel inset at the right. The FujiMod wordmark sits beside the lines.
The block sits at the end of the help bar clear of the menu's hints: RIGHT
(stock hints at the left) or LEFT (a theme moved the hints to the right).
LEFT is the same block moved left until the word is 5 px from the edge, so
switching sides moves the overlay's retained pixels without redrawing them.
In live view the wordmark shows at LIVE_BRAND and the full version to its
right, or under it on some bodies (live_version). A community build adds its
username as a second line (live_lines). Bodies in MENU_SCREENS draw
the same menu larger; the block keeps its size and moves with the help bar.
"""
SCREEN_WIDTH = 720
SCREEN_HEIGHT = 480
EDGE_PADDING = 5             # from the screen edge the block sits against
RIGHT, LEFT = 0, 1           # FUJIMOD_FOOTER_RIGHT, FUJIMOD_FOOTER_LEFT in fujimod.h
SIDES = (RIGHT, LEFT)
CENTER_Y = 454               # cap-block center; includes room for 4 px descenders
LINE_PITCH = 20              # detail baseline to baseline
GAP = 14                     # between the word and the detail block
# Live view: the word alone, 5 px from the left edge, its 22 px caps level with
# the stock top row's digits (rows 14..35).
LIVE_BRAND = (5, 14)
# Bodies whose live view puts the version on its own line under the word, at this top row. The
# X-T4 2.12 repaints a rectangle of its top row (from about x 120, down to about row 45) in the
# surface on screen while idle, which wiped the version beside the word until the next draw: it
# flickered (camera, 2026-11-28). The word, left of that rectangle, did not.
LIVE_VERSION_BELOW = {'xt4-212': 52}
# Bodies whose rear screen shows the 720x480 menu at a larger (width, height). The X-T4 2.12 draws
# it at 900x600, 1.25 times: the block placed for 720x480 sat over the seventh row of SET UP, half
# a row above its last one, instead of beside BACK EXIT (camera video, 2026-11-28).
MENU_SCREENS = {'xt4-212': (900, 600), 'gfx100s-213': (1024, 768), 'xt30ii-204': (900, 600)}


def text_width(text, glyphs):
    """Pen advance of text (glyphs: {ch: {"advance", ...}}), last gap excluded."""
    return sum(glyphs[ch]['advance'] for ch in text) - (glyphs[text[-1]]['advance'] - glyphs[text[-1]]['width'])


def live_version(brand_width, brand_baseline, detail_baseline, firmware=None):
    """Top-left of the live-view version: GAP right of the word, on its baseline, or on its own
    line under the word on the bodies in LIVE_VERSION_BELOW."""
    if firmware in LIVE_VERSION_BELOW:
        return (LIVE_BRAND[0], LIVE_VERSION_BELOW[firmware])
    return (LIVE_BRAND[0] + brand_width + GAP, LIVE_BRAND[1] + brand_baseline - detail_baseline)


def live_lines(brand_width, brand_baseline, detail_baseline, firmware=None):
    """Top-lefts of a community build's live-view version and the username under it. Beside the
    word, the two lines are centered on its caps. On the bodies in LIVE_VERSION_BELOW the username
    takes the version's place under the word: the X-T4 2.12 shows only the first 72 rows
    (LABEL_HEIGHT, lib/menu/screen-overlays/xt4-212/frame_tick.c), so the version, a line lower,
    is seen in the menu footer only. The username is clear of the stock top row, from near x 322."""
    x, y = live_version(brand_width, brand_baseline, detail_baseline, firmware)
    if firmware in LIVE_VERSION_BELOW:
        return (x, y + LINE_PITCH), (x, y)
    y = LIVE_BRAND[1] + (brand_baseline - LINE_PITCH - detail_baseline) // 2
    return (x, y), (x, y + LINE_PITCH)


def layout(line_widths, brand_width, brand_baseline, detail_baseline, side=RIGHT, firmware=None):
    """{'brand': (x, y), 'lines': [(x, y), ...]}: top-left corners of the
    word image and of each line's glyph-sheet rows. *_baseline are the
    baseline rows inside those images, which are also their cap heights
    (the images start at the cap top). firmware selects its MENU_SCREENS size."""
    width, height = MENU_SCREENS.get(firmware, (SCREEN_WIDTH, SCREEN_HEIGHT))
    center_y = CENTER_Y * height // SCREEN_HEIGHT
    count = len(line_widths)
    block = LINE_PITCH * (count - 1) + detail_baseline     # cap top to last baseline
    top = center_y - block // 2
    brand_y = center_y - brand_baseline // 2
    left = width - EDGE_PADDING - max(line_widths)
    brand_x = left - GAP - brand_width
    shift = EDGE_PADDING - brand_x if side == LEFT else 0
    return {
        'brand': (brand_x + shift, brand_y),
        'lines': [(width - EDGE_PADDING - line + shift, top + LINE_PITCH * i)
                  for i, line in enumerate(line_widths)],
    }
