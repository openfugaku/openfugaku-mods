"""Native MF snap movement, saved settings and published badge per distance.

Missing MF/AEAF input support or native lens completion is a failing path;
these guides neither patch lens state nor manufacture a completed movement.
"""
from io import BytesIO
import json
from pathlib import Path
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.build_overlay import build_overlay_mask
from tools.walkthroughs import saved_settings


ITEM = ref(menu='snap_focus_distance_item')
# User-facing choice, native infinity-direction pulse target, metres.
DISTANCES = (
    ('OFF', None, None), ('0.3m', 206, .3), ('1m', -26, 1),
    ('1.5m', -57, 1.5), ('2m', -73, 2), ('2.5m', -82, 2.5),
    ('3.5m', -93, 3.5), ('5m', -101, 5), ('INF', -119, 0),
    ('HYPERFOCAL', None, None),
)
HYPERFOCAL = len(DISTANCES) - 1
# Aperture ring position, displayed F-number in hundredths, and the
# hyperfocal target at c = 0.02 mm: INF + floor(267 * 0.02 * N).
APERTURES = (('8', 800, -77), ('16', 1600, -34))
TICKS_PER_SECOND = 12_000_000
ASSETS = Path(__file__).resolve().parents[2]/'lib/focus/camera/preset-mark/assets'


def _signed(camera, address, size=4):
    return int.from_bytes(camera.board.read_memory(address, size, 0), 'little', signed=True)


def _runtime(camera, field):
    offset = camera.inventory.constant('snap_runtime_' + field + '_offset')
    return camera.word(camera.symbols['snap_runtime'] + offset)


def _counter(camera, offset):
    return camera.word(camera.symbols['snap_log'] + offset)


def _wait(camera, predicate, message, *, seconds=5, detail=None):
    deadline = camera.board.virtual_ticks + seconds*TICKS_PER_SECOND
    while not predicate():
        if camera.board.virtual_ticks >= deadline:
            raise AssertionError(message if detail is None else (message, detail()))
        camera.advance(250_000)


def _f_number(camera):
    """The shooting display's F-number in hundredths (ov48u_record_state +0x136)."""
    display = camera.word(camera.symbols['ov48u_record_state'])
    return int.from_bytes(camera.board.read_memory(display + 0x136, 2, 0), 'little') if display else 0


def _hyperfocal_target(camera):
    """lib/hyperfocal's target from the displayed F-number, as an independent oracle."""
    f_number = min(max(_f_number(camera), 280), 1600)
    return -119 + 267 * camera.word('snap_coc_um') * f_number // 100_000


def _hyperfocal_text(target):
    decimeters = min((685 + 913818 // (target + 119)) // 1000, 999)
    return f'H {decimeters // 10}m' if decimeters >= 100 else f'H {decimeters // 10}.{decimeters % 10}m'


def _triangle_x(camera, target):
    """graphics.c snap_triangle_x: interpolation between distance-table rows."""
    count = camera.word('snap_distance_count')
    pulses = [struct.unpack('<h', camera.board.read_memory(camera.symbols['snap_distance_table'] + 8 * i, 2, 0))[0]
              for i in range(count)]
    xs = [int.from_bytes(camera.board.read_memory(camera.symbols['snap_triangle_x_table'] + 2 * i, 2, 0), 'little')
          for i in range(count)]
    if target <= pulses[0]:
        return xs[0]
    for i in range(1, count):
        if target <= pulses[i]:
            numerator = (xs[i] - xs[i - 1]) * (target - pulses[i - 1])
            step = abs(numerator) // (pulses[i] - pulses[i - 1])
            return xs[i - 1] + (step if numerator >= 0 else -step)
    return xs[-1]


def _show_indicators(camera, guide):
    camera.return_to_shooting()
    camera._capture(allow_selection_change=True)
    with guide.step('Show the shooting indicators'):
        camera.set_display_level('standard')


def _confirm_choice(camera, guide, index):
    camera.return_to_shooting()
    camera.select_menu_item(ITEM)
    camera.open_menu_item(ITEM)
    with guide.step(f'Confirm {DISTANCES[index][0]} is selected'):
        assert camera.menu()['selected_item']['value'] == index
    camera.return_to_shooting()


_LENS_OPTIONS = dict(direction='FM_SNAP_FOCUS_LENS_DIRECTION', position='FM_SNAP_FOCUS_LENS_POSITION',
                     motion='FM_SNAP_FOCUS_LENS_MOTION')


def _lens_offsets(firmware):
    """focus_state field offsets the EXR II preset compiles for this body: its
    configurable defaults (X70 1.10) under the body's firmware options."""
    mods = Path(__file__).resolve().parents[2]
    declared = json.loads((mods/'lib'/'focus'/'exr2'/'preset'/'lib.json').read_text())['configurable']
    chosen = json.loads((mods/'fujimod.json').read_text()).get('firmware_options', {}).get(
        firmware, {}).get('lib-focus/exr2/preset', {})
    return {field: chosen.get(name, declared[name]['default']) for field, name in _LENS_OPTIONS.items()}


def _lens(camera):
    base = camera.symbols['focus_state']
    offsets = _lens_offsets(camera.catalog.firmware_id)
    return dict(position=_signed(camera, base+offsets['position'], 2),
                direction=camera.word(base+offsets['direction']), motion=camera.word(base+offsets['motion']))


def _input_setting(camera, name):
    """A ui_input_settings word by its X70 field name, at this body's offset."""
    from tools.walkthroughs.stock_settings import offset
    return camera.word(camera.symbols['ui_input_settings'] + offset(camera, name))


def _select(camera, guide, index):
    label = DISTANCES[index][0]
    with guide.step(t'Choose {ITEM.path()}'):
        camera.select_menu_item(ITEM)
    camera.open_menu_item(ITEM)
    with guide.step(f'Choose {label}'):
        current = camera.menu()['selected_item']['value']
        camera.until('up' if index < current else 'down',
            lambda menu: menu['selected_item']['value'] == index, 10)
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


def _pixels(camera):
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))
    assert pixels.shape == (480, 720, 3), pixels.shape
    return pixels


def _badge(camera, index, *, fired=False, absent=False, target=None):
    """Wait for the expected badge in a completed stock OSD frame."""
    deadline = camera.board.virtual_ticks + 5 * TICKS_PER_SECOND
    while True:
        try:
            _assert_badge(camera, index, fired=fired, absent=absent, target=target)
            return
        except AssertionError:
            if camera.board.virtual_ticks >= deadline:
                raise
        camera.advance(50_000)


def _assert_badge(camera, index, *, fired=False, absent=False, target=None):
    """Read actual published pixels; atlas is solely the expected glyph mask."""
    import numpy as np
    from PIL import Image
    pixels = _pixels(camera)
    x, y = camera.word('snap_badge_x'), camera.word('snap_badge_y')
    h = camera.word('snap_badge_h')
    region = pixels[y:y+h, x:x+120]
    cyan = np.abs(region.astype(int)-np.array((112, 196, 245))).max(axis=2) < 5
    if absent:
        assert int(cyan.sum()) < 30, ('Disabled snap badge remains visible', int(cyan.sum()))
        return
    assert camera.word('snap_enabled') == 1
    expected_kind = 1 if fired else 0
    kind = 0 if _runtime(camera, 'ov_started') == _runtime(camera, 'ov_fired') else _runtime(camera, 'gfx_kind')
    assert kind == expected_kind, ('Unexpected native badge state', kind, expected_kind)
    assert int(cyan.sum()) > (700 if fired else 100), ('Native badge is missing', int(cyan.sum()))
    atlas = np.asarray(Image.open(ASSETS/'glyphs.png').convert('RGBA'))
    metrics = json.loads((ASSETS/'glyphs.json').read_text())
    glyphs = {glyph['ch']: glyph for glyph in metrics['glyphs']}
    if index == HYPERFOCAL:
        target = _hyperfocal_target(camera) if target is None else target
        text = _hyperfocal_text(target)
    else:
        target, text = DISTANCES[index][1], DISTANCES[index][0]
    label_x = x+camera.word('snap_label_x')
    label_y = y+camera.word('snap_label_y')
    foreground = np.array((14, 24, 32) if fired else (112, 196, 245))
    for char in text:
        glyph = glyphs[char]
        mask = atlas[:, glyph['x']:glyph['x']+glyph['width'], 3] > 250
        if not mask.any():  # A space has no ink.
            label_x += glyph['advance']
            continue
        drawn = pixels[label_y:label_y+metrics['height'], label_x:label_x+glyph['width']]
        assert drawn.shape[:2] == mask.shape
        agreement = (np.abs(drawn.astype(int)-foreground).max(axis=2) < 5)[mask]
        assert agreement.size and float(agreement.mean()) > .9, ('Wrong native distance label', text, char)
        label_x += glyph['advance']
    # The triangle follows the target on the compiled distance-table scale.
    # The actual raster must contain the appropriate hollow/filled asset there.
    count = camera.word('snap_distance_count')
    assert 0 < count <= 40
    if index != HYPERFOCAL:
        entries = [struct.unpack('<h6s', camera.board.read_memory(
            camera.symbols['snap_distance_table']+8*i, 8, 0)) for i in range(count)]
        nearest = min(range(count), key=lambda i: abs(entries[i][0]-target))
        assert entries[nearest][1].split(b'\0')[0].decode() == text
    tri_x = _triangle_x(camera, target)
    triangle = np.asarray(Image.open(ASSETS/('tri_filled.png' if fired else 'tri_hollow.png')).convert('RGBA'))
    ty = camera.word('snap_triangle_y')
    tx = tri_x-triangle.shape[1]//2
    mask = triangle[:, :, 3] > 250
    mask &= ~build_overlay_mask(camera, mask.shape, x=tx, y=ty)
    rendered = pixels[ty:ty+triangle.shape[0], tx:tx+triangle.shape[1]]
    assert rendered.shape[:2] == mask.shape
    error = np.abs(rendered.astype(int)-triangle[:, :, :3].astype(int)).max(axis=2)[mask]
    assert error.size and float((error < 5).mean()) > .9, ('Wrong native triangle', text, fired)


def _saved(camera, index, target):
    settings = saved_settings.section(camera, 'snap_focus')
    if settings is None:
        return False
    # The generated codec stores only differences from the schema defaults.
    if settings.get('enabled', True) != bool(index):
        return False
    # OFF preserves the previously selected hyperfocal mode for later use.
    if settings.get('hyperfocal', False) != bool(camera.word('snap_hyperfocal')):
        return False
    metres = settings.get('distance_m', 1)
    if target == -119:
        return metres == 0
    # Validate the file's inverse optical model represents this actual pulse
    # target, rather than equating rounded menu text with exact optical range.
    return metres > 0 and abs((-119 + 1827615/(20000*metres-370))-target) < .6


def _verify(camera, guide, index, target):
    label, pulses, _ = DISTANCES[index]
    _show_indicators(camera, guide)
    assert _input_setting(camera, 'disp_mode') in (0, 8), \
        'Shooting indicators were not selected before verification'
    assert _input_setting(camera, 'focus_mode') == 0, 'Focus switch did not reach MF'
    assert _signed(camera, camera.symbols['snap_target']) == target
    with guide.step(f'View {label} in manual focus'):
        assert camera.session.state['ui']['mode'] == 3
        _badge(camera, index, absent=not index)
    _wait(camera, lambda: _saved(camera, index, target), 'Native settings save did not finish')
    before = _lens(camera)
    snapped, at_target, forwarded = _counter(camera, 0x28), _counter(camera, 0x2c), _counter(camera, 8)
    if index == HYPERFOCAL:
        _verify_hyperfocal(camera, guide)
        return
    with guide.step('Tap AE/AF-L'):
        camera.tap_control('af_ae_lock_button')
    if not index:
        assert _counter(camera, 8) > forwarded, 'OFF did not forward to the stock button handler'
        assert _counter(camera, 0x28) == snapped and _counter(camera, 0x2c) == at_target
        def idle():
            state = camera.session.state['ui']
            return (not _lens(camera)['motion'] and state['mode'] == 3
                    and not state['busy'] and not state['pending'])
        _wait(camera, idle, 'Native button path did not return to idle REC')
        with guide.step('Snap Focus remains off'):
            assert _signed(camera, camera.symbols['snap_target']) == target
            _badge(camera, index, absent=True)
        return
    def reached():
        lens = _lens(camera)
        aim = pulses + (0 if lens['direction'] == 1 else camera.word('snap_reversal_offset'))
        return not lens['motion'] and abs(lens['position']-aim) <= camera.word('snap_tolerance')
    _wait(camera, reached, f'Native lens did not reach {label}', detail=lambda: _lens(camera))
    assert _counter(camera, 0x28) > snapped or _counter(camera, 0x2c) > at_target
    with guide.step(f'View the filled {label} badge and triangle'):
        assert reached()
        _badge(camera, index, fired=True)
    _wait(camera, lambda: _runtime(camera, 'ov_started') == _runtime(camera, 'ov_fired'), 'Native badge clear timer did not finish')
    with guide.step(f'View the armed {label} preset'):
        assert reached()
        _badge(camera, index)
    camera.guide.report.setdefault('snap_results', []).append(dict(
        choice=index, label=label, target=pulses, before=before, after=_lens(camera)))


def _verify_hyperfocal(camera, guide):
    """The target follows the aperture ring: each position re-aims the next tap."""
    for ring, f_number, nominal in APERTURES:
        with guide.step(f'Turn the aperture ring to F{ring}'):
            camera.set_control_position('aperture_ring', ring, lambda: _f_number(camera) == f_number)
        target = _hyperfocal_target(camera)
        assert target == nominal, ('Hyperfocal target', ring, _f_number(camera), target)
        text = _hyperfocal_text(target)
        with guide.step(f'View the {text} hyperfocal preset'):
            _badge(camera, HYPERFOCAL, target=target)
        snapped, at_target = _counter(camera, 0x28), _counter(camera, 0x2c)
        with guide.step('Tap AE/AF-L'):
            camera.tap_control('af_ae_lock_button')
        def reached():
            lens = _lens(camera)
            aim = target + (0 if lens['direction'] == 1 else camera.word('snap_reversal_offset'))
            return not lens['motion'] and abs(lens['position']-aim) <= camera.word('snap_tolerance')
        _wait(camera, reached, f'Native lens did not reach {text}', detail=lambda: (target, _lens(camera)))
        assert _counter(camera, 0x28) > snapped or _counter(camera, 0x2c) > at_target
        with guide.step(f'View the filled {text} badge and triangle'):
            assert reached()
            _badge(camera, HYPERFOCAL, fired=True, target=target)
        _wait(camera, lambda: _runtime(camera, 'ov_started') == _runtime(camera, 'ov_fired'),
              'Native badge clear timer did not finish')
        camera.guide.report.setdefault('snap_results', []).append(dict(
            choice=HYPERFOCAL, label=text, aperture=ring, f_number=_f_number(camera), target=target, after=_lens(camera)))


def _distance(index):
    @walkthrough(f'Set and use MF Snap Focus {DISTANCES[index][0]}')
    def distance(camera, guide):
        with guide.step('Set MF and show the shooting indicators'):
            camera.set_display_level('standard')
            camera.set_focus_mode('mf')
            assert _input_setting(camera, 'focus_mode') == 0
        # Seed the opposite enabled state using native input. Reselecting a
        # default must still invoke an accepted commit in the recorded segment.
        _select(camera, guide, 2 if index == 0 else 0)
        target = (_signed(camera, camera.symbols['snap_target']) if index in (0, HYPERFOCAL)
                  else DISTANCES[index][1])
        _select(camera, guide, index)
        camera.verify_option('snap_focus_distance_item', index,
            lambda camera, guide: _confirm_choice(camera, guide, index))
        _verify(camera, guide, index, target)
    distance.walkthrough_factory = True
    return distance


off = _distance(0)
point_three_metres = _distance(1)
one_metre = _distance(2)
one_point_five_metres = _distance(3)
two_metres = _distance(4)
two_point_five_metres = _distance(5)
three_point_five_metres = _distance(6)
five_metres = _distance(7)
infinity = _distance(8)
hyperfocal = _distance(HYPERFOCAL)
