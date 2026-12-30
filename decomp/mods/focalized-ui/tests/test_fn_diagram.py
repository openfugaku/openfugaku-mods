"""FUNCTION (Fn) SETTING diagram: each body shows only its own art, and each
Fn row's mark sits on that row's button."""
from pathlib import Path
import json

import pytest

HERE = Path(__file__).resolve().parents[1]
from decomp.mods.focalized_ui import gen_fn_diagram as gen  # noqa: E402

FIRMWARES = ['x70-110', 'xe2s-111', 'xe2-411']
BODIES = json.loads((HERE / 'fn-diagram/bodies.json').read_text())
# The X-E2 and X-E2S share one body and button layout.
DRAWING = {'xe2': 'xe2s.svg'}


def read(path):
    return path.read_bytes()


@pytest.mark.parametrize('firmware_id', FIRMWARES)
def test_body_shows_only_its_own_art(firmware_id):
    body = gen.body_id(firmware_id)
    kind, _, _ = gen.diagram(firmware_id, read)
    choice = BODIES.get(body)
    if kind == 'stock':
        # Stock's FN_BUTTONS (0xff00038d) is X70 art in every one of these firmwares.
        assert body == 'x70'
    elif kind == 'drawn':
        assert choice == DRAWING.get(body, f'{body}.svg')
    else:
        assert choice is None


def test_every_drawing_names_its_body():
    for body, choice in BODIES.items():
        assert choice in ('stock', DRAWING.get(body, f'{body}.svg')), body
        if choice != 'stock':
            assert (gen.ROOT / 'fujimod/catalog/bodies' / body / 'controls.json').is_file()


@pytest.mark.parametrize('firmware_id', [f for f in FIRMWARES
                                         if BODIES.get(gen.body_id(f), 'stock') != 'stock'])
def test_marks_sit_on_their_buttons(firmware_id):
    _, svg, marks = gen.diagram(firmware_id, read)
    bounds = gen.path_bounds(svg.decode())
    width, height = gen.CANVAS
    seen = set()
    for field, ident, (x, y, w, h) in marks:
        assert (x, y, w, h) == bounds[ident], field
        assert w > 0 and h > 0 and x >= 0 and y >= 0 and x + w <= width and y + h <= height, field
        assert ident not in seen, field
        seen.add(ident)
    # Highlights fill the button's shape, so no two may share a pixel; the
    # ring-shaped selector keys' boxes overlap, their shapes do not.
    painted = {}
    spans = gen.button_spans(svg.decode())
    for _, ident, _ in marks:
        for x, y, w in spans[ident]:
            for px in range(x, x + w):
                assert painted.setdefault((px, y), ident) == ident, (ident, painted[(px, y)])


def inside(polygon, x, y):
    return sum(1 for cx in gen.crossings(polygon, y) if cx <= x) % 2 == 1


@pytest.mark.parametrize('firmware_id', ['xe2s-111', 'xe2-411'])
def test_highlight_stays_inside_the_button_shape(firmware_id):
    """Every filled row lies wholly inside its button's drawn face: the
    round Fn7 and the curved selector keys leave their box corners clear."""
    _, svg, marks = gen.diagram(firmware_id, read)
    spans = gen.button_spans(svg.decode())
    paths = {e.get('id'): gen.outline(e.get('d', '')) for e in gen.ET.fromstring(svg.decode())
             if e.get('id')}
    for _, ident, (bx, by, bw, bh) in marks:
        rows = spans[ident]
        assert rows, ident
        for x, y, w in rows:
            assert bx <= x and x + w <= bx + bw and by <= y < by + bh, ident
            for step in range(0, 11):
                for fy in (0.001, 0.5, 0.999):
                    assert inside(paths[ident], x + 0.001 + (w - 0.002) * step / 10, y + fy), (ident, x, y, w)
        area = sum(w for _, _, w in rows)
        face = sum(b - a for y in range(by, by + bh)
                   for a, b in zip(*[iter(gen.crossings(paths[ident], y + 0.5))] * 2))
        assert 0.7 * face <= area <= face, ident
    fn7 = spans['fn7_button']
    _, _, (x7, y7, w7, h7) = next(m for m in marks if m[1] == 'fn7_button')
    assert sum(w for _, _, w in fn7) < 0.9 * w7 * h7  # a disc, not its box


@pytest.mark.parametrize('firmware_id', ['xe2s-111', 'xe2-411'])
def test_xe2s_fn_rows_are_the_camera_buttons(firmware_id):
    # AE sends KEY_AE (Fn1), AUTO/DEL sends KEY_DELETE
    # (Fn2), RIGHT is Fn5; Fn7 is on the top plate. The X-E2 has the same rows.
    _, _, marks = gen.diagram(firmware_id, read)
    assert [ident for _, ident, _ in marks] == [
        'fn1_button', 'fn2_button', 'selector.up', 'selector.left',
        'selector.right', 'selector.down', 'fn7_button']
    boxes = {ident: box for _, ident, box in marks}
    assert boxes['fn7_button'][1] < 160  # top view
    lcd_left = 127  # LCD frame at 12 mm from the body's left edge
    assert all(x + w < lcd_left for x, _, w, _ in (boxes['fn1_button'], boxes['fn2_button']))


def test_svg_compiles_inside_the_stock_body_box():
    _, svg, _ = gen.diagram('xe2s-111', read)
    vector = gen.compile_svg(svg.decode())
    assert tuple(round(v) for v in vector.size) == (420, 408)


@pytest.mark.parametrize('firmware_id', ['xe2s-111', 'xe2-411'])
def test_drawn_body_paints_stock_gray(firmware_id, tmp_path):
    """A drawn body carries stock's X70 body paint (155 gray): the page draws
    a GVFF's own paint, so the SVG compiler's black ink would be black on
    black and the body would not show."""
    import re
    import struct
    from tools.gvff import GVFF
    gen.generate(tmp_path, firmware_id)
    header = (tmp_path / gen.OUTPUT).read_text()
    data = re.search(r'focalized_fn_body_data\[\][^=]*= \{([0-9,]+)\};', header).group(1)
    # Packed artwork keeps its paints where any GVFF has them.
    vector = GVFF.parse(bytes(int(b) for b in data.split(',')))
    assert [paint.parameters[:4] for paint in vector.paints] == [
        tuple(struct.unpack('<f', struct.pack('<f', v))[0] for v in (155 / 255,) * 3 + (1.0,))]
