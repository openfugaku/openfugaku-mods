"""Pixel reading of a menu list and of the same list collapsed beside an
option popup (stock's parent column), on the 720x480 LCD screenshot.

Stock draws the collapsed column from the list's own rows: each row keeps
its icon where the list draws it; an unselected row shows its value
left-aligned after the icon (cut at the popup's edge, AUTO -> AUT), and the
selected row shows its name. A row without a value in the list (a submenu,
AUTOFOCUS SETTING) shows its icon alone. These helpers read, per row, whether
there is an icon, whether there is text, and the text's glyph mask, so a
walkthrough can compare the column with the list it came from.
"""
import numpy as np

ROWS = 7
TOP, PITCH = 72, 48
ICON = (114, 166)          # the row icon, in the list and in the column
COLUMN_TEXT = (176, 246)   # the column's value or name, left of the popup
LIST_VALUE = (600, 696)    # a list row's right-aligned value (stock's end at 694),
                           # clear of CUPERTINO's rounded platter ends
INK = 40                   # channel distance from the row's paper (CUPERTINO's
                           # dimmed column: #636366 on #272728)
MIN_INK = 12               # pixels that make a mark
# The selected row's name in the column only has to be drawn here: CUPERTINO
# draws it #1c1c1e on its #262627..#2a2a2b platter, nearly invisible (an open
# readability defect of that theme, which menu-theme/contrast skips; the
# platter itself varies by up to 5).
FAINT_INK = 7


def _band(pixels, row, x0, x1):
    y = TOP + PITCH * row
    return pixels[y + 5:y + PITCH - 5, x0:x1].astype(int)


def _paper(pixels, row, right=COLUMN_TEXT[1]):
    """The row's dominant color from its icon's end to right (paper or plate)."""
    area = _band(pixels, row, ICON[1], right).reshape(-1, 3)
    colors, counts = np.unique(area, axis=0, return_counts=True)
    return colors[counts.argmax()]


def ink(pixels, row, x0, x1, paper=None, threshold=INK):
    """Boolean glyph mask of one row between x0 and x1."""
    band = _band(pixels, row, x0, x1)
    paper = _paper(pixels, row) if paper is None else paper
    return np.abs(band - paper).max(axis=2) > threshold


def marked(mask):
    return int(mask.sum()) >= MIN_INK


def trimmed(mask):
    """The mask cut to its ink's columns (rows kept: same baseline)."""
    columns = np.flatnonzero(mask.any(axis=0))
    return mask[:, columns[0]:columns[-1] + 1] if len(columns) else mask[:, :0]


def same_text(a, b, minimum=.8):
    """Whether two glyph masks drawn in the same font show the same text:
    the columns that carry ink agree, within two pixels of shift. Columns,
    not pixels: a theme draws the same text bolder on another plate."""
    a, b = trimmed(a).any(axis=0), trimmed(b).any(axis=0)
    if not len(a) or not len(b):
        return len(a) == len(b)
    width = max(len(a), len(b))
    a = np.pad(a, (0, width - len(a)))
    b = np.pad(b, (0, width - len(b)))
    best = 0.
    for dx in (-2, -1, 0, 1, 2):
        shifted = np.roll(b, dx)
        union = (a | shifted).sum()
        best = max(best, (a & shifted).sum() / union if union else 1.)
    return best >= minimum


LIST_TEXT = (166, 696)      # a list row's name and value


def list_rows(pixels):
    """Per list row: icon present, value present and the row's text mask.
    Rows below the last one with any mark are not on the page."""
    out = []
    for row in range(ROWS):
        paper = _paper(pixels, row, LIST_VALUE[1])
        value = ink(pixels, row, *LIST_VALUE, paper)
        text = ink(pixels, row, *LIST_TEXT, paper)
        out.append(dict(icon=marked(ink(pixels, row, *ICON, paper)), value=marked(value), text=marked(text), mask=text))
    while out and not (out[-1]['icon'] or out[-1]['text']):
        out.pop()
    return out


def column_rows(pixels):
    out = []
    for row in range(ROWS):
        text = ink(pixels, row, *COLUMN_TEXT)
        out.append(dict(icon=marked(ink(pixels, row, *ICON)), text=marked(text), mask=text,
                        faint_icon=marked(ink(pixels, row, *ICON, threshold=FAINT_INK)),
                        faint_text=marked(ink(pixels, row, *COLUMN_TEXT, threshold=FAINT_INK))))
    return out


def compare(listed, column, selected, values=True, disabled=()):
    """Differences between a list page and its collapsed column; selected is
    the popup's row on the page. values: the column shows unselected rows'
    values (SHOOTING MENU); otherwise every row's name (SET-UP). disabled:
    rows the list draws dimmed (LENS MODULATION OPTIMIZER on the X-E2S),
    which the dimmed column draws only faintly."""
    problems = []
    for row, (a, b) in enumerate(zip(listed, column)):
        faint = row == selected or row in disabled
        icon = b['faint_icon'] if faint else b['icon']
        if a['icon'] != icon:
            problems.append((row, 'no icon' if a['icon'] else 'icon not in the list'))
        if row == selected:
            if a['text'] and not b['faint_text']:
                problems.append((row, 'no name'))
        elif not values:
            if a['text'] and not b['text']:
                problems.append((row, 'no name'))
        elif not a['icon'] and not a['value']:
            # A centered notice row without icon or value (PROGRAM AE):
            # DEFAULT leaves it blank beside a popup, CUPERTINO cuts its text.
            continue
        elif a['value'] != (b['faint_text'] if faint else b['text']):
            problems.append((row, 'no value' if a['value'] else 'text without a value in the list'))
    for row in range(len(listed), len(column)):
        if column[row]['icon'] or column[row]['text']:
            problems.append((row, 'row not in the list'))
    return problems


def compare_lists(first, second, skip=()):
    """Differences between two draws of the same list page (cursor on the
    list, focus on the tab strip): the same rows, icons and text."""
    problems = []
    if len(first) != len(second):
        problems.append(('rows', len(first), len(second)))
    for row, (a, b) in enumerate(zip(first, second)):
        if row in skip:
            continue
        if (a['icon'], a['text'], a['value']) != (b['icon'], b['text'], b['value']):
            problems.append((row, 'marks differ'))
        elif a['text'] and not same_text(a['mask'], b['mask']):
            problems.append((row, 'text differs'))
    return problems
