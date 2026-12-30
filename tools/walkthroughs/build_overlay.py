"""Assertion coordinates for the compiled FujiMod build overlay artwork."""
from tools.walkthroughs.card_json import card_json
from pathlib import Path
import re
import struct


ASSETS = Path(__file__).resolve().parents[2]/'decomp/mods/fujimod/assets'


def _string(camera, pointer):
    return bytes(camera.board.read_memory(pointer, 256, 0)).split(b'\0', 1)[0].decode('ascii')


def live_view(camera):
    """The overlay's own test: REC mode with no menu open draws the word alone."""
    ui = camera.check(camera.session.sample(False))['ui']
    return (ui['mode'] == camera.catalog.modes['record']
            and not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']))


def footer_side(camera):
    """Where the overlay put the last menu footer: 0 the right of the help bar,
    1 the left, None hidden because the hints left neither end clear."""
    side = camera.word('fujimod_footer_side')
    assert side in (0, 1, 2), side
    return None if side == 2 else side


def identity_pixels(camera, *, live=None, side=None, alpha_threshold=250):
    """Ink coordinates from source artwork and compiled layout; opaque by default.

    Live view (``live``, observed when None) shows the word at
    ``fujimod_live_brand_at`` and ``fujimod_live_version`` to its right; every
    other screen the word and both ``fujimod_lines`` on ``side`` of the help
    bar (0 right, 1 left; by default the side the overlay chose, which must
    not be hidden).

    This is an assertion mask only. No host pixels are submitted to the camera,
    LCD, recorder or guide; every image under test is the published scanout.
    """
    import numpy as np
    from PIL import Image
    points, colors = [], []
    def append(image, x, y):
        rows, columns = np.nonzero(image[:, :, 3] > alpha_threshold)
        points.extend(zip((rows+y).tolist(), (columns+x).tolist()))
        colors.extend([(255, 255, 255)]*len(rows))
    if live is None:
        live = live_view(camera)
    if live:
        anchor, lines = camera.symbols['fujimod_live_brand_at'], [camera.symbols['fujimod_live_version']]
        builder = camera.symbols.get('fujimod_live_builder')
        if builder and _string(camera, struct.unpack('<hhI', camera.board.read_memory(builder, 8, 0))[2]):
            lines.append(builder)
    else:
        if side is None:
            side = footer_side(camera)
            assert side is not None, 'The menu footer is hidden'
        anchor = camera.symbols['fujimod_brand_at'] + 4*side
        lines = [camera.symbols['fujimod_lines'] + 16*side + 8*index for index in range(2)]
    brand = np.asarray(Image.open(ASSETS/'brand.png').convert('RGBA'))
    x, y = struct.unpack('<2h', camera.board.read_memory(anchor, 4, 0))
    append(brand, x, y)
    atlas = np.asarray(Image.open(ASSETS/'glyphs.png').convert('RGBA'))
    metadata = card_json((ASSETS/'glyphs.json').read_text())
    glyphs = {glyph['ch']: glyph for glyph in metadata['glyphs']}
    actual = []
    for line in lines:
        x, y, pointer = struct.unpack('<hhI', camera.board.read_memory(line, 8, 0))
        text = _string(camera, pointer)
        actual.append(text)
        for char in text:
            glyph = glyphs[char]
            append(atlas[:, glyph['x']:glyph['x']+glyph['width']], x, y)
            x += glyph['advance']
    expected = tuple(camera.inventory.string(camera.inventory.word(line+4)) for line in lines)
    assert tuple(actual) == expected, (actual, expected)
    if live:
        assert re.fullmatch(r'\d+\.\d+\.\d+(\.\d+)?-\w+', expected[0]), expected
        assert all(text.startswith('@') for text in expected[1:]), expected
    else:
        assert expected[0].split()[0] == camera.catalog.entry['model']
        assert expected[1] == 'github.com/openfugaku' or expected[1].startswith('@'), expected
    assert points and all(0 <= row < 480 and 0 <= col < 720 for row, col in points)
    return np.asarray(points), np.asarray(colors), actual


def build_overlay_mask(camera, shape, *, x=0, y=0, live=None):
    """Pixels covered by enabled overlay ink within an LCD region.

    Include partial alpha coverage, but leave transparent glyph interiors and
    spaces available to the underlying UI's assertions. Nothing is drawn or
    changed on the camera.
    """
    import numpy as np
    mask = np.zeros(shape, dtype=bool)
    if ('build_overlay_enabled' not in camera.symbols
            or not camera.word('build_overlay_enabled')):
        return mask
    if camera.check(camera.session.sample(False))['ui']['mode'] == camera.catalog.modes['play']:
        return mask
    if live is None:
        live = live_view(camera)
    if not live and footer_side(camera) is None:
        return mask
    points, _, _ = identity_pixels(camera, live=live, alpha_threshold=0)
    rows, columns = points[:, 0]-y, points[:, 1]-x
    inside = ((rows >= 0) & (rows < shape[0])
              & (columns >= 0) & (columns < shape[1]))
    mask[rows[inside], columns[inside]] = True
    return mask


def foreign_ink(pixels, points, *, margin=2, tolerance=48):
    """Fraction of the identity block's free pixels that differ from its background.

    The block is the bounding box of ``points`` (identity ink rows and columns,
    any alpha) grown by ``margin``; free pixels lie more than ``margin`` from
    any ink. The help bar behind the identity is one color, so a hint drawn
    under or over the identity shows here as pixels far from the median.
    """
    import numpy as np
    pixels = np.asarray(pixels, dtype=int)
    ink = np.zeros(pixels.shape[:2], dtype=bool)
    ink[points[:, 0], points[:, 1]] = True
    near = ink.copy()
    for dy in range(-margin, margin+1):
        for dx in range(-margin, margin+1):
            near |= np.roll(np.roll(ink, dy, 0), dx, 1)
    top, left = max(0, points[:, 0].min()-margin), max(0, points[:, 1].min()-margin)
    bottom, right = points[:, 0].max()+margin+1, points[:, 1].max()+margin+1
    free = pixels[top:bottom, left:right][~near[top:bottom, left:right]]
    return float((np.abs(free-np.median(free, axis=0)).max(axis=1) > tolerance).mean())


def assert_identity_clear(camera, pixels):
    """No other ink (a hint) lies within the menu footer's block at either end
    of the help bar where the footer is drawn.

    The screenshot can show the render before the one ``fujimod_footer_side``
    describes, so each end is judged by what it shows.
    """
    import numpy as np
    pixels = np.asarray(pixels)
    footer_side(camera)
    shown = []
    for end in (0, 1):
        points, expected, _ = identity_pixels(camera, live=False, side=end)
        observed = pixels[points[:, 0], points[:, 1]].astype(int)
        drawn = float((np.abs(observed-expected).max(axis=1) < 5).mean())
        if drawn > .98:
            ink, _, _ = identity_pixels(camera, live=False, side=end, alpha_threshold=0)
            foreign = foreign_ink(pixels, ink)
            assert foreign < .01, ('Build identity overlaps other footer ink', end, foreign)
            shown.append(dict(side=end, foreign_ink=foreign))
        else:
            assert drawn < .2, ('Build identity is partly covered', end, drawn)
    assert len(shown) < 2, shown
    camera.guide.report.setdefault('build_identity_clear', []).append(dict(shown=shown))
