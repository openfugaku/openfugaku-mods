"""Independent expected output geometry and passive published-pixel assertions.

Recording checks read stopped guest RAM. Playback checks also inspect its native consumer. No menu callback, renderer,
photo, peripheral completion or display publication is supplied by this file.
"""
from dataclasses import dataclass
from contextlib import contextmanager, nullcontext
from functools import lru_cache
import math
from tools.walkthroughs.stock_settings import value


@dataclass(frozen=True)
class Aspect:
    label: str
    code: int
    dimensions: tuple[tuple[int, int], ...]  # L, M, S; explicit JPEG oracle


ASPECTS = (
    Aspect('17:6', 393233, ((4896, 1728), (3456, 1216), (2496, 880))),
    Aspect('65:24', 1572929, ((4896, 1808), (3456, 1280), (2496, 920))),
    Aspect('2.35:1', 1310767, ((4896, 2080), (3456, 1472), (2496, 1064))),
    Aspect('16:9', 589840, ((4896, 2760), (3456, 1944), (2496, 1408))),
    Aspect('3:2', 131075, ((4896, 3264), (3456, 2304), (2496, 1664))),
    Aspect('4:3', 196612, ((4352, 3264), (3072, 2304), (2224, 1664))),
    Aspect('5:4', 262149, ((4080, 3264), (2880, 2304), (2080, 1664))),
    Aspect('7:6', 393223, ((3808, 3264), (2688, 2304), (1936, 1664))),
    Aspect('1:1', 65537, ((3264, 3264), (2304, 2304), (1664, 1664))),
)
# Presets that start disabled; EDIT ASPECT RATIOS enables them.
OPTIONAL_ASPECTS = (
    Aspect('2.39:1', 6553839, ((4896, 2048), (3456, 1448), (2496, 1048))),
    Aspect('1.85:1', 1310757, ((4896, 2648), (3456, 1872), (2496, 1352))),
)
# A 24 MP body's own JPEG sizes for the ratios it has, from the size table its stock code
# holds: X-T20 2.11 0x14b1ef0 (jpeg_dims_by_size_aspect), image size then eAspect.
STOCK_DIMENSIONS = {
    'xt20-211': {'3:2': ((6000, 4000), (4240, 2832), (3008, 2000)),
                 '16:9': ((6000, 3376), (4240, 2384), (3008, 1688)),
                 '1:1': ((4000, 4000), (2832, 2832), (2000, 2000))},
}
SURROUNDS = ('BLACK', 'SEMI-TRANSPARENT', 'LINE')
LINE_WEIGHT = 3  # pixels, inside the retained frame
DESQUEEZES = ('OFF', '1.25X', '1.33X', '1.50X', '1.60X', '1.80X', '2.00X')
FACTORS = (100, 125, 133, 150, 160, 180, 200)
GUIDELINES = ('GRID 9', 'GRID 24', 'HD FRAMING', 'GOLDEN RATIO',
              'GOLDEN SPIRAL - BOTTOM LEFT', 'GOLDEN SPIRAL - BOTTOM RIGHT',
              'GOLDEN SPIRAL - TOP LEFT', 'GOLDEN SPIRAL - TOP RIGHT', 'DYNAMIC SYMMETRY')
ASPECT_3_2 = next(index for index, aspect in enumerate(ASPECTS) if aspect.label == '3:2')
DYNAMIC_SYMMETRY = GUIDELINES.index('DYNAMIC SYMMETRY')


def select_choice(camera, index, *, limit=20):
    menu = camera.menu()
    current = menu['selected_item']['value']
    # A list need not be in value order (stock's IMAGE QUALITY with ULTRAFINE above FINE).
    listed = [row['value'] for row in menu.get('raw_items', ())]
    place = listed.index if {index, current} <= set(listed) else int
    camera.until('up' if place(index) < place(current) else 'down',
                 lambda menu: menu['selected_item']['value'] == index, limit)
    assert camera.menu()['selected_item']['value'] == index


@contextmanager
def guide_step(guide, title, *, hold):
    """A guide step, or no step at all while a prerequisite is replayed.

    Replayed prerequisites record no screenshots, so their captures are pure
    cost inside the guided walkthrough's CPU budget.
    """
    if getattr(guide, '_preparing', False):
        yield
        return
    with guide.step(title, hold=hold):
        yield


def apply_menu_choice(camera, guide, item, index, label, *, hold=1.5, observe=None,
                      row_step=True, choice_step=True, illustrate_path=True,
                      capture_commit=True, commit=None):
    """Navigate to the row, open its options, choose one and close.

    `row_step=False` folds the row's own selection into the choice's step, and
    `choice_step=False` leaves the choice to the caller's own illustrated
    postcondition: a guide that repeats one row for many values spends its CPU
    budget on screens another step photographs anyway. `illustrate_path=False`
    is the same as `row_step=False`. `capture_commit=False` closes the option
    list without capturing a frame for the commit. `commit` replaces the press
    that applies the choice, for a guide that acts while the choice is saved.

    A camera adapter that offers `apply_menu_choice` makes the choice itself:
    an X-Processor 4 body's catalog decodes no stock menus for a menu
    reference to resolve through, and its adapter reaches the row by the
    tables the firmware links (`emulator.viewer.xt4_212.stock_menu`)."""
    row_step = row_step and illustrate_path
    chooser = getattr(camera, 'apply_menu_choice', None)
    if chooser is not None:
        # A body whose catalog decodes no stock menus: its adapter walks the stock menu tables itself.
        if commit is not None:
            raise ValueError('This camera adapter applies the choice itself')
        chooser(guide, item, index, label, hold=hold, observe=observe, row_step=row_step, choice_step=choice_step)
        return
    from fujimod.walkthroughs import ref
    from tools.walkthroughs.menu_labels import new_style, open_value, select_reference

    reference = ref(menu=item)
    firmware = getattr(getattr(camera, 'catalog', None), 'firmware_id', None)
    stock_xe2 = firmware == 'xe2-411' and not new_style(camera)

    def select_and_open(step):
        with step:
            if stock_xe2:
                camera.select_menu_item(reference)
            else:
                row = select_reference(camera, reference)
        if stock_xe2:
            camera.open_menu_item(reference)
        else:
            open_value(camera, reference, row=row)

    if row_step:
        select_and_open(guide_step(guide, t'Choose {reference.path()}', hold=hold))
    step = guide_step(guide, f'Choose {label}', hold=hold) if choice_step else nullcontext()
    with step:
        if not row_step:
            select_and_open(nullcontext())
        if choice_step and observe is not None:
            observe(camera, guide)
        select_choice(camera, index)

    if commit is not None:
        commit()
    else:
        commit_menu_choice(camera, capture=capture_commit)


def commit_menu_choice(camera, *, capture=True):
    menu = getattr(camera, 'focalized_ui_menu', None)
    if not capture and menu is not None and menu.open(camera.board):
        camera.press_and_wait('menu', lambda: menu.popup_state(camera.board) == 'closed',
                              'the option list gone after the choice', seconds=15)
    else:
        camera.press('menu')
        wait_for_choice_close(camera)


def wait_for_choice_close(camera):
    # Focalized UI moves the option list out after the apply and puts stock's
    # cursor back on the row once it has gone: the choice is made when the
    # page is on top again.
    menu = getattr(camera, 'focalized_ui_menu', None)
    if menu is not None and menu.open(camera.board):
        camera.wait_until(lambda: menu.popup_state(camera.board) == 'closed',
                          'the option list gone after the choice', seconds=15, track_frames=False)


def manual_focus(camera, guide):
    # Stock reads the focus selector only while shooting: a move with a menu
    # open never reaches the focus mode, there or after the menu closes
    # (X-E2S 1.11 and X70 1.10 after IMAGE QUALITY's picker).
    camera.return_to_shooting()
    with guide.step('Set the focus switch to MF'):
        camera.set_focus_mode('mf')
        assert value(camera, 'focus_mode') == 0


def image_size(camera):
    size = value(camera, 'ea_pixel')
    assert size in (0, 1, 2), ('Unknown native image size', size)
    return size


def cropped_dimensions(code, width, height):
    """A mod ratio's crop of a width x height still: the JPEG's 16 x 8 blocks, nearest."""
    across, down = code & 0xffff, code >> 16
    block = lambda numerator, denominator, size: (2 * numerator + denominator * size) // (2 * denominator * size) * size
    if width * down >= height * across:
        return min(width, block(height * across, down, 16)), height
    return width, min(height, block(width * down, across, 8))


def aspect_dimensions(firmware, aspect):
    """This body's JPEG dimensions (L, M, S) of ASPECTS[aspect]."""
    selected = ASPECTS[aspect]
    stock = STOCK_DIMENSIONS.get(firmware)
    if stock is None:
        return selected.dimensions
    if selected.label in stock:
        return stock[selected.label]
    return tuple(cropped_dimensions(selected.code, *size) for size in stock['3:2'])


def body_firmware(camera):
    return getattr(getattr(camera, 'catalog', None), 'firmware_id', None)


def photo_dimensions(camera, aspect):
    """This camera's JPEG dimensions (L, M, S) of ASPECTS[aspect]."""
    return aspect_dimensions(body_firmware(camera), aspect)


def expected_frame(aspect, factor, viewport, firmware=None):
    """Expected retained frame in the source OSD's 640/720 by 480 space."""
    width, height = aspect_dimensions(firmware, aspect)[0]
    width *= factor
    height *= 100
    nearest = lambda n, d: (n + d // 2) // d
    if width * 480 >= height * 720:
        w, h = 720, nearest(height * 720, width)
    else:
        w, h = nearest(width * 480, height), 480
    if viewport == 640:
        w = nearest(w * 8, 9)
    assert viewport in (640, 720)
    return (viewport - w) // 2, (480 - h) // 2, w, h


def _graphics(camera):
    """Read the native output's OSD windows, including cached hardware layers."""
    import numpy as np
    from emulator.viewer.graphics_memory import compose_graphics
    if (osd_plane := getattr(camera, 'osd_plane', None)) is not None:
        return [osd_plane()]
    memory = camera.osd_memory
    instance = memory.lcd_instance() if getattr(camera, '_selected_output', 'lcd') == 'lcd' else 0
    assert instance is not None, 'No selected OSD output'
    buffer = None if instance is None else memory.read_buffer(instance)
    planes = memory.read_graphics(instance, stock_buffer=buffer)
    assert planes is not None, 'No coherent published OSD windows'
    width, height = memory.canvas_size(instance)
    assert height == 480 and width in (640,720), (width,height)
    return [np.asarray(compose_graphics(memory.inspect, width, height, planes))]


def _rectangles(frame, viewport):
    x, y, w, h = frame
    return [(0, 0, x, 480), (x+w, 0, viewport-x-w, 480),
            (x, 0, w, y), (x, y+h, w, 480-y-h)]


def _fraction(pixels, rectangles, predicate):
    areas = [pixels[y:y+h, x:x+w] for x, y, w, h in rectangles if w > 0 and h > 0]
    if not areas:
        return 1.0
    return sum(int(predicate(area).sum()) for area in areas) / sum(area.shape[0]*area.shape[1] for area in areas)


def guideline_lines(frame, index, viewport):
    x, y, w, h = frame
    nearest = lambda n, d: (n + d // 2) // d
    if index in (0, 1):
        columns, rows = ((3, 3), (6, 4))[index]
        return ([(x+nearest(w*i, columns)-1, y, 2, h) for i in range(1, columns)]
                + [(x, y+nearest(h*i, rows)-1, w, 2) for i in range(1, rows)])
    if index == 3:
        gx, gy = nearest(w*381966, 1000000), nearest(h*381966, 1000000)
        # canvas_guides.c's native line packet uses an exclusive raster endpoint:
        # its height=2 produces one horizontal LCD row. Horizontal scaling
        # expands its one logical column to two on the 720-pixel canvas.
        stroke = 2 if viewport == 720 else 1
        return [(x, y+gy, w, 1), (x, y+h-gy-2, w, 1),
                (x+gx, y, stroke, h), (x+w-gx-2, y, stroke, h)]
    if index == DYNAMIC_SYMMETRY:
        result = set()
        for (x0, y0), (x1, y1) in dynamic_symmetry_segments(frame, viewport):
            length = max(abs(x1 - x0), abs(y1 - y0), 1)
            for step in range(round(length) + 1):
                fraction = step / length
                px = round(x0 + (x1 - x0) * fraction)
                py = round(y0 + (y1 - y0) * fraction)
                result.add((max(x, px - 1), max(y, py - 1), 3, 3))
        return sorted(result)
    if index >= 4:
        spiral = golden_spiral_rectangle(frame)
        sx, sy, sw, sh = spiral
        dividers, curve = _golden_spiral_construction(index - 4)

        def screen(point):
            px, py = point
            return sx + px * sw / 640, sy + (396 - py) * sh / 396

        result = set()
        for (x0, y0), (x1, y1) in dividers:
            x0, y0 = screen((x0, y0)); x1, y1 = screen((x1, y1))
            left, top = round(min(x0, x1) - 1), round(min(y0, y1) - 1)
            width, height = max(3, round(abs(x1 - x0) + 2)), max(3, round(abs(y1 - y0) + 2))
            result.add((left, top, width, height))
        points = [screen(point) for point in curve]
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            length = max(abs(x1 - x0), abs(y1 - y0), 1)
            for step in range(round(length) + 1):
                fraction = step / length
                px = round(x0 + (x1 - x0) * fraction)
                py = round(y0 + (y1 - y0) * fraction)
                result.add((max(sx, px - 1), max(sy, py - 1), 3, 3))
        return sorted(result)
    assert index == 2
    physical = w if viewport == 720 else w*9//8
    if physical*9 <= h*16:
        span = nearest(physical*9, 16)
        return [(x, y+(h-span)//2, w, 2), (x, y+(h+span)//2-2, w, 2)]
    span = nearest(h*16, 9)
    if viewport == 640:
        span = nearest(span*8, 9)
    return [(x+(w-span)//2, y, 2, h), (x+(w+span)//2-2, y, 2, h)]


def _intersection(a, b, c, d):
    denominator = (b[0]-a[0])*(d[1]-c[1]) - (b[1]-a[1])*(d[0]-c[0])
    if abs(denominator) < 1e-9:
        return None
    t = ((c[0]-a[0])*(d[1]-c[1]) - (c[1]-a[1])*(d[0]-c[0])) / denominator
    return a[0] + (b[0]-a[0])*t, a[1] + (b[1]-a[1])*t


def _dynamic_symmetry_physical(frame, viewport):
    """Physical-pixel diagonals, reciprocals and eyes, frame origin at 0.

    A reciprocal from corner A is the perpendicular from A to the diagonal
    BD that misses A, extended to the frame edge. Its eye is where it meets
    that diagonal.
    """
    _, _, w, h = frame
    width = w * (9 / 8 if viewport == 640 else 1)
    corners = ((0, 0), (width, 0), (width, h), (0, h))
    segments = [(corners[0], corners[2]), (corners[1], corners[3])]
    eyes = []
    for index, (ax, ay) in enumerate(corners):
        (bx, by), (dx, dy) = corners[(index + 1) % 4], corners[(index + 3) % 4]
        # Direction perpendicular to BD, pointing into the frame.
        px, py = -(dy - by), dx - bx
        if px * (width / 2 - ax) + py * (h / 2 - ay) < 0:
            px, py = -px, -py
        t = min((width - ax) / px if px > 0 else -ax / px if px < 0 else math.inf,
                (h - ay) / py if py > 0 else -ay / py if py < 0 else math.inf)
        end = (ax + px * t, ay + py * t)
        segments.append(((ax, ay), end))
        eyes.append(_intersection((ax, ay), end, (bx, by), (dx, dy)))
    for ex, ey in eyes:
        segments += [((ex, 0), (ex, h)), ((0, ey), (width, ey))]
    # Opposite eyes share each vertical and horizontal line.
    unique = []
    for segment in segments:
        if not any(all(math.dist(p, q) < 1e-6 for p, q in zip(segment, other)) for other in unique):
            unique.append(segment)
    return unique, eyes


def dynamic_symmetry_segments(frame, viewport):
    """Diagonals, reciprocals and eye lines in source OSD coordinates."""
    x, y, _, _ = frame
    scale = 9 / 8 if viewport == 640 else 1
    segments, _ = _dynamic_symmetry_physical(frame, viewport)
    return [((x + x0 / scale, y + y0), (x + x1 / scale, y + y1)) for (x0, y0), (x1, y1) in segments]


def dynamic_symmetry_eyes(frame, viewport):
    """The four eyes in source OSD coordinates."""
    x, y, _, _ = frame
    scale = 9 / 8 if viewport == 640 else 1
    _, eyes = _dynamic_symmetry_physical(frame, viewport)
    return [(x + ex / scale, y + ey) for ex, ey in eyes]


@lru_cache(maxsize=32)
def _dynamic_symmetry_mask(frame, viewport):
    import numpy as np
    from PIL import Image, ImageDraw
    expected = Image.new('1', (viewport, 480))
    draw = ImageDraw.Draw(expected)
    segments = dynamic_symmetry_segments(frame, viewport)
    for start, end in segments:
        draw.line((start, end), fill=1, width=3)
    # Crossings overlap two translucent strokes; their alpha is not the guide's.
    crossings = Image.new('1', (viewport, 480))
    mark = ImageDraw.Draw(crossings)
    for index, (a, b) in enumerate(segments):
        for c, d in segments[index + 1:]:
            point = _intersection(a, b, c, d)
            if point is not None:
                px, py = point
                mark.ellipse((px-6, py-6, px+6, py+6), fill=1)
    return np.asarray(expected) & ~np.asarray(crossings)


def golden_spiral_rectangle(frame):
    x, y, width, height = frame
    if width * 1000000 >= height * 1618034:
        spiral_height = height
        spiral_width = (height * 1618034 + 500000) // 1000000
    else:
        spiral_width = width
        spiral_height = (width * 1000000 + 809017) // 1618034
    return x + (width - spiral_width) // 2, y + (height - spiral_height) // 2, spiral_width, spiral_height


@lru_cache(maxsize=32)
def _spiral_curve_mask(frame, position, viewport):
    """Independent orientation-specific quarter-circle stroke samples."""
    import numpy as np
    from PIL import Image, ImageDraw
    scale = 9 / 8 if viewport == 640 else 1
    x, y, width, height = frame
    sx, sy, sw, sh = golden_spiral_rectangle((x*scale, y, width*scale, height))
    def curve(index):
        _, points = _golden_spiral_construction(index)
        return [(round((sx + px*sw/640)/scale), round(sy + (396-py)*sh/396))
                for px, py in points]
    expected = Image.new('1', (viewport, 480))
    ImageDraw.Draw(expected).line(curve(position), fill=1, width=3)
    others = Image.new('1', (viewport, 480))
    draw = ImageDraw.Draw(others)
    for other in range(4):
        if other != position:
            # Exclude intersections even after both orientations move by the
            # permitted three pixels. Shared borders cannot identify a spiral.
            draw.line(curve(other), fill=1, width=15)
    return np.asarray(expected) & ~np.asarray(others)


def guideline_fraction(pixels, frame, index, viewport):
    """Match ideal geometry with bounded native vector-raster alignment."""
    visible = ((pixels[:, :, :3].max(axis=2) < 8)
               & (pixels[:, :, 3] >= 120) & (pixels[:, :, 3] <= 135))
    return guideline_mask_fraction(visible, frame, index, viewport)


def guideline_mask_fraction(visible, frame, index, viewport):
    """Match observed line pixels to the expected guideline geometry."""
    if index < 4:
        return _fraction(visible, guideline_lines(frame, index, viewport), lambda area: area), (0, 0)
    if index == DYNAMIC_SYMMETRY:
        expected = _dynamic_symmetry_mask(tuple(frame), viewport)
    else:
        expected = _spiral_curve_mask(tuple(frame), index-4, viewport)
    candidates = []
    for dy in range(-3, 4):
        for dx in range(-3, 4):
            left, top = max(0, dx), max(0, dy)
            right, bottom = min(viewport, viewport+dx), min(480, 480+dy)
            mask = expected[top-dy:bottom-dy, left-dx:right-dx]
            denominator = int(mask.sum())
            assert denominator > 100, ('No distinctive guide samples', frame, index)
            fraction = int((visible[top:bottom, left:right] & mask).sum()) / denominator
            candidates.append((fraction, (dx, dy)))
    # Stock overlay_draw_scaled_resource uses integer percentage zooms
    # (overlay_drawing_api.c:692-694). The native BR capture's divider lands
    # at x441/y290 versus ideal x444/y293. Preserve the ideal golden curve
    # with only this bounded raster alignment and the original .08 threshold.
    return max(candidates, key=lambda candidate: candidate[0])


def _golden_spiral_construction(position):
    """Independent golden-square tiling and quarter-circle centerline oracle."""
    width, height = 640.0, 396.0
    phi = (1 + math.sqrt(5)) / 2
    construction_height = width / phi
    dividers = [((0, 0), (width, 0)), ((width, 0), (width, construction_height)),
                ((width, construction_height), (0, construction_height)),
                ((0, construction_height), (0, 0))]
    # Construct from the previous arc's endpoint and tangent, independently
    # of the resource generator's shrinking rectangle and corner selection.
    endpoint = (width, 0.0)
    curve = [endpoint]
    for index in range(11):
        radius = construction_height / phi ** index
        angle = index * math.pi / 2
        cx = endpoint[0] - radius * math.cos(angle)
        cy = endpoint[1] - radius * math.sin(angle)
        if index % 4 == 0:
            divider = ((cx, cy), (cx, cy + radius))
        elif index % 4 == 1:
            divider = ((cx - radius, cy), (cx, cy))
        elif index % 4 == 2:
            divider = ((cx, cy - radius), (cx, cy))
        else:
            divider = ((cx, cy), (cx + radius, cy))
        dividers.append(divider)
        for step in range(1, 13):
            theta = angle + step * math.pi / 24
            curve.append((cx + radius * math.cos(theta), cy + radius * math.sin(theta)))
        endpoint = curve[-1]
        if radius / phi < 3:
            break

    def transform(point):
        u, v = point[0] / width, point[1] / construction_height
        if position & 1:
            u = 1 - u
        if position & 2:
            v = 1 - v
        return u * width, v * height

    return ([(transform(start), transform(end)) for start, end in dividers],
            [transform(point) for point in curve])


def native_code(code):
    """Added aspects keep the native setting at 3:2; the mod crops the JPEG."""
    return 2 if code == (16 | 9<<16) else 3 if code == (1 | 1<<16) else 1


def stock_window(camera, aspect):
    """Whether stock itself frames this ratio: where stock's own aspect setting holds 16:9 and 1:1
    (lib/aspect-choice selection.c), the mod stores 3:2 for them and draws no frame."""
    return body_firmware(camera) in STOCK_DIMENSIONS and native_code(ASPECTS[aspect].code) != 1


def assert_aspect(camera, aspect):
    code = ASPECTS[aspect].code
    stored = ASPECTS[ASPECT_3_2].code if stock_window(camera, aspect) else code
    assert camera.word('shape_aspect_ratio') == stored, (camera.word('shape_aspect_ratio'), stored)
    assert value(camera, 'aspect') == native_code(code)


def _framing_matches(camera, aspect, *, surround, factor, guideline, main):
    """Published rows whose mask, line or guideline matches the choice."""
    matches = []
    diagnostics = []
    for pixels in _graphics(camera):
        viewport = pixels.shape[1]
        frame = expected_frame(aspect, factor, viewport, body_firmware(camera))
        masks = _rectangles(frame, viewport)
        if factor != 100:
            # The fitted video window already supplies black outside its
            # bounds. OSD crop masks are required only over visible video.
            left, top = main.state['window_origin']
            width, height = main.state['window_size']
            canvas_width = main.state['canvas'][0]
            left, width = left * viewport // canvas_width, width * viewport // canvas_width
            masks = [(max(x,left), max(y,top),
                      max(0,min(x+w,left+width)-max(x,left)),
                      max(0,min(y+h,top+height)-max(y,top))) for x,y,w,h in masks]
        black = lambda a: (a[:, :, :3].max(axis=2) < 8)
        alpha = lambda a, low, high: ((a[:, :, 3] >= low) & (a[:, :, 3] <= high))
        fractions = {}
        if surround is not None and stock_window(camera, aspect):
            fractions['mask'] = _fraction(pixels, masks, lambda a: black(a) & alpha(a, 120, 255))
            passed = fractions['mask'] < .02
        elif surround in (0, 1):
            lo, hi = ((250, 255), (120, 135))[surround]
            fractions['mask'] = _fraction(pixels, masks, lambda a: black(a) & alpha(a, lo, hi))
            passed = fractions['mask'] > .65
        elif surround == 2:
            x, y, w, h = frame
            # LINE draws on the retained image's own edge pixels, all four sides.
            weight = LINE_WEIGHT
            edges = [(x, y, weight, h), (x+w-weight, y, weight, h), (x, y, w, weight), (x, y+h-weight, w, weight)]
            fractions['border'] = _fraction(pixels, edges, lambda a: (a[:, :, :3].min(axis=2) > 245) & alpha(a, 250, 255))
            passed = fractions['border'] > .65
        else:
            passed = True
        if guideline is not None:
            fractions['guideline'], alignment = guideline_fraction(pixels, frame, guideline, viewport)
            passed &= fractions['guideline'] > (.08 if guideline >= 4 else .55)
        diagnostics.append(dict(viewport=viewport, frame=frame, fractions=fractions))
        if guideline is not None:
            diagnostics[-1]['guideline_alignment'] = alignment
        if passed:
            matches.append(diagnostics[-1])
    return matches, diagnostics


def _published_framing(camera, aspect, *, surround, factor, guideline):
    """Whether the selected output currently publishes the requested framing.

    Closing a menu hands the display back to stock a frame later: until then
    the saved OSD window still names the closed menu, shows no window at all,
    or carries the previous mask. The live raster can also be an intermediate
    blank frame while the sensor resumes.
    """
    from .memory import main_image
    try:
        main = main_image(camera)
        if main is None or main.rgb is None or float(main.rgb.std()) <= 5:
            return False
        matches, _ = _framing_matches(camera, aspect, surround=surround, factor=factor,
                                      guideline=guideline, main=main)
    except (AssertionError, ValueError, RuntimeError):
        return False
    return bool(matches)


def _wait_quietly(camera, predicate, description, seconds):
    """Wait without recording frames; running out of time is left to the assertion that follows."""
    try:
        if hasattr(camera, 'osd_plane'):
            camera.wait_until(predicate, description, seconds=seconds)
            return
        from tools.walkthroughs.progress import TICKS_PER_SECOND
        from tools.walkthroughs.waits import wait_until
        wait_until(camera, predicate, description,
                   deadline=camera.board.virtual_ticks + round(seconds * TICKS_PER_SECOND),
                   track_frames=False, sample_recording=False)
    except TimeoutError:
        pass


def wait_for_shooting_view(camera, aspect, *, surround=None, factor=100, guideline=None,
                           seconds=3):
    """Wait for the requested framing to be published before asserting it.

    The checks below read published pixels. A menu that has just closed, a
    retired OSD window or a blank live frame is still the display for a
    moment; a genuine mismatch still fails the assertion that follows.
    """
    def published():
        return _published_framing(camera, aspect, surround=surround, factor=factor,
                                  guideline=guideline)
    _wait_quietly(camera, published, 'published shooting framing', seconds)


def recording_ui(camera):
    """The stock UI state of a shooting view: ``mode`` (3 in REC), ``busy`` and ``pending``."""
    if hasattr(camera, 'osd_plane'):
        # X-Processor Pro: ui_mode has its own REC value and no session sampler.
        ui = camera.menu_state()['ui']
        return dict(ui, mode=3 if camera.mode() == camera.catalog.modes['record'] else camera.mode())
    return camera.check(camera.session.state_reader(camera.board))['ui']


def wait_for_recording_idle(camera, seconds=3):
    """Wait for stock to finish the UI requests an input just started.

    An applied setting can leave a short stock request pending after the
    input is consumed (X-E2S 1.11: ASPECT RATIO from the EV dial holds
    readiness category-two bit 0x2000 for up to about 30 ms). A request
    that never completes still fails the assertion that follows.
    """
    def idle():
        ui = recording_ui(camera)
        return ui['mode'] == 3 and not ui['busy'] and not ui['pending']
    _wait_quietly(camera, idle, 'idle REC before the framing check', seconds)


def assert_recording(camera, aspect, *, surround=None, factor=100, guideline=None):
    """Check the published scene plus masks/lines, not just stored settings."""
    import numpy as np
    wait_for_recording_idle(camera)
    ui = recording_ui(camera)
    assert ui['mode'] == 3 and not ui['busy'] and not ui['pending'], ui
    if hasattr(camera, 'osd_plane'):
        assert not camera.menu_active()
    else:
        assert not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
    assert_aspect(camera, aspect)
    assert camera.word('shape_desqueeze') in ((0,) if factor == 100 else (factor,))
    if surround is not None:
        observed_surround = camera.word('shape_surround_view')
        assert observed_surround == surround, (
            f'Expected {SURROUNDS[surround]} surround, observed value {observed_surround}')
    wait_for_shooting_view(camera, aspect, surround=surround, factor=factor, guideline=guideline)
    from .memory import main_image
    main = main_image(camera)
    assert main is not None and main.rgb is not None, 'No published native shooting scene'
    assert float(main.rgb.std()) > 5, 'The native shooting image is blank'
    if factor != 100:
        # Desqueeze must reach the video scanout geometry, not merely move
        # the OSD crop masks. These guides use the native 3:2 source.
        canvas = tuple(main.state.get('canvas', (main.state['width'], main.state['height'])))
        assert canvas[0] in (640, 720) and canvas[1] == 480, main.state
        native_aspect = ASPECT_3_2
        left, top, width, height = expected_frame(native_aspect, factor, canvas[0], body_firmware(camera))
        # width/height describe the DMA source raster; Q12 scaling publishes
        # its destination extent separately, without shrinking that source.
        window = main.state.get('window_size', (main.state['width'], main.state['height']))
        assert tuple(window) == (width, height), main.state
        assert tuple(main.state.get('window_origin', (0, 0))) == (left, top), main.state
    matches, diagnostics = _framing_matches(camera, aspect, surround=surround, factor=factor,
                                            guideline=guideline, main=main)
    assert matches, ('Published framing does not match the chosen option', diagnostics)
    camera.guide.report.setdefault('shape_output_checks', []).append(dict(
        aspect=ASPECTS[aspect].label, factor=factor, surround=surround, guideline=guideline,
        published=matches, main=dict(main.state)))
    return matches


def visible_photo_bounds(pixels, expected, *, black_level=24):
    """Measure the real default scene inside native black letterbox pixels.

    The declared default scene remains above the black level at its boundaries.
    Playback permits near-black JPEG bars; opaque review masks use level 8.
    Black/near-black playback bars are excluded; OSD pixels are never read.
    This must fail if a different scene cannot support the same observation.

    A scene with deep shadows (the X-E2's rendering of the default scene has
    about 12% of its pixels at or below 24) cannot pass the fraction check at
    `black_level`; the bounds are then measured at level 8, where only exact
    bars are black. Everything else is still asserted: the box must be more
    than 90% scene and have the saved shape.
    """
    import numpy as np
    height, width = pixels.shape[:2]
    for level in (black_level, 8) if black_level > 8 else (black_level,):
        scene = np.max(pixels[:, :, :3], axis=2) > level
        rows = np.flatnonzero(scene.sum(axis=1) >= max(2, width//20))
        columns = np.flatnonzero(scene.sum(axis=0) >= max(2, height//20))
        assert rows.size and columns.size, 'Cannot distinguish the native photo from black playback bars'
        x, y = int(columns[0]), int(rows[0])
        w, h = int(columns[-1])+1-x, int(rows[-1])+1-y
        if float(scene[y:y+h, x:x+w].mean()) > .9:
            break
    assert float(scene[y:y+h, x:x+w].mean()) > .9, 'Native scene does not support a reliable visible crop bound'
    # At most two output pixels of native scaler/chroma alignment. This
    # checks visible scene geometry, independently of the DMA raster shape.
    assert abs(w*expected[1]-h*expected[0]) <= 2*max(expected), (
        'Visible native photo is stretched or has the wrong crop', (x, y, w, h), expected)
    return x, y, w, h


def _assert_decoder_origin(decoder, provenance):
    expected = dict(kind='decoder', source=decoder['destination'] & 0x3fffffff,
        bytes=decoder['output_bytes'], completed_tick=decoder['completed_tick'])
    assert {key: provenance[0].get(key) for key in expected} == expected


def _unmasked_playback(camera, photo):
    from tools.walkthroughs.photos import playback_consumer
    def masked(value):
        return any(record['kind'] == 'packed422-threshold-copy' for record in value['provenance'])
    observation = playback_consumer(camera, photo, full_resolution=True)
    if observation is None or masked(observation):
        # A step advances real playback: a blink or an in-flight scaler can
        # temporarily replace the completed photo consumer. Measure only the
        # native unmasked primary JPEG, retaining every provenance assertion.
        if observation is not None:
            camera.guide.report.setdefault('shape_playback_blinks', []).append(observation)
        def unmasked():
            value = playback_consumer(camera, photo, full_resolution=True)
            return value is not None and not masked(value)
        camera.wait_until(unmasked, 'unmasked photo between native highlight blinks', seconds=3)
    observation = camera.observe_playback(photo)
    assert not masked(observation)
    return observation


def _assert_xpp_playback(camera, photo, expected):
    """The saved JPEG the decoder consumed, then the picture in the video plane the LCD scans out."""
    import numpy as np
    from .memory import main_canvas, main_image
    decoded = camera.guide.report['playback'][-1]
    assert camera.mode() == camera.playback_ui_mode and decoded['path'] == photo['path'], decoded
    assert tuple(decoded['dimensions']) == tuple(expected), (decoded, expected)
    frame = main_image(camera)
    assert frame is not None, 'No published playback plane'
    visible = np.asarray(main_canvas(frame))
    assert float(visible.std()) > 5, 'Playback photo pixels are blank'
    bounds = visible_photo_bounds(visible, expected)
    x, y, width, height = bounds
    scene = visible[y:y+height, x:x+width]
    # The bars and the color channels differ even when the photo itself is uniform.
    assert np.any(scene != scene[0, 0]), 'Playback photo pixels are blank'
    camera.guide.report.setdefault('shape_playback_checks', []).append(dict(
        path=photo['path'], dimensions=expected, decoder=decoded['decoder'], main=dict(frame.state),
        visible_scene_bounds=bounds))


def assert_playback(camera, photo, expected):
    """Join actual saved JPEG → decoder → Resize → published photo pixels."""
    if hasattr(camera, 'osd_plane'):
        return _assert_xpp_playback(camera, photo, expected)
    # The illustrated step may advance to another real display buffer.
    observation = _unmasked_playback(camera, photo)
    decoder, resize, main = (observation[name] for name in ('decoder', 'resize', 'main'))
    assert tuple(observation['dimensions']) == tuple(expected)
    shift = decoder['downsample']
    assert shift in (0, 1, 2, 3), decoder
    assert (decoder['width'], decoder['height']) == (expected[0] >> shift, expected[1] >> shift), (decoder, expected)
    geometry = resize['geometry']
    physical = lambda address: (int(address, 16) if isinstance(address, str) else address) & 0x3fffffff
    provenance = observation['provenance']
    _assert_decoder_origin(decoder, provenance)
    final_resize = provenance[-1]
    assert final_resize['kind'] == 'resize'
    assert final_resize['geometry'] == geometry
    assert final_resize['completed_tick'] == resize['completed_tick']
    assert final_resize['started_tick'] >= decoder['completed_tick']
    # The information screen scales the whole playback raster, including its
    # bars. Its DMA rectangle can start before the picture inside that raster.
    display = final_resize['display_rectangle']
    photo_rectangle = observation['photo_rectangle']
    assert main['stride'] == geometry['pitch']
    assert (physical(main['source']) + display['y'] * main['stride'] + display['x'] * 2
            == physical(geometry['destination'])), 'Playback DMA destination differs from scanout'
    for axis, extent in (('x', 'width'), ('y', 'height')):
        assert 0 <= display[axis] <= photo_rectangle[axis]
        assert (0 < photo_rectangle[extent]
                <= display[axis] + display[extent] - photo_rectangle[axis]), 'Photo exceeds the playback DMA rectangle'
        assert display[axis] + display[extent] <= main[extent]
    width, height = main['width'], main['height']
    # Native playback may put a cropped photo inside a letterboxed raster;
    # the info screen scales that raster again. JPEG/decoder dimensions are
    # the exact saved-shape oracle. Observe the published window independently.
    assert width > 0 and height > 0
    canvas_width, canvas_height = main.get('canvas', (width, height))
    left, top = main.get('window_origin', (0, 0))
    assert 0 <= left < canvas_width and 0 <= top < canvas_height
    assert left+width <= canvas_width and top+height <= canvas_height
    from .memory import main_image, main_canvas
    frame = main_image(camera)
    assert frame is not None and physical(frame.state['source']) == physical(main['source'])
    import numpy as np
    visible = np.asarray(main_canvas(frame))[top:top+height, left:left+width]
    assert visible.shape[:2] == (height, width) and float(visible.std()) > 5, 'Playback photo pixels are blank'
    scene_bounds = visible_photo_bounds(visible, expected)
    camera.guide.report.setdefault('shape_playback_checks', []).append(dict(
        path=photo['path'], dimensions=expected,
        decoder=decoder, resize=resize, main=dict(main), provenance=provenance,
        photo_rectangle=photo_rectangle, visible_scene_bounds=scene_bounds))


def photograph(camera, guide, aspect, *, dimensions=None, factor=100, surround=0):
    """Complete REC → S1/S2 → current-photo playback → physical info button."""
    selected = ASPECTS[aspect]
    expected = photo_dimensions(camera, aspect)[image_size(camera)] if dimensions is None else dimensions
    camera.half_press_shutter()
    with guide.step(f'View the {selected.label} framing'):
        assert_aspect(camera, aspect)
    assert_recording(camera, aspect, surround=surround, factor=factor)
    with guide.step('Press the shutter to take a photo'):
        photo = camera.take_photo()
        assert tuple(photo['dimensions']) == expected, (photo, expected)
    with guide.step('Press PLAY to view the photo'):
        playback = camera.enter_playback(photo)
        assert playback['path'] == photo['path']
        assert tuple(playback['dimensions']) == expected
    assert_playback(camera, photo, expected)
    with guide.step('Press DISP/BACK to show photo information',
                    f'{expected[0]} × {expected[1]} pixels.'):
        information = camera.show_photo_information()
        assert information['info_display'] is True
        assert information['info_screen'] in ('UILIB_SUB_SCR_PLAYINFO', 'UILIB_SUB_SCR_PLAYINFO2'), information
        assert information['path'] == photo['path']
        assert tuple(information['dimensions']) == expected, (information, expected)
    assert_playback(camera, photo, expected)
    with guide.step('Half-press the shutter to return to shooting'):
        camera.half_press_shutter()
        camera.return_to_shooting()
    assert_recording(camera, aspect, surround=surround, factor=factor)
