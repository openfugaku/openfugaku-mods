"""Capture the native X-T20 live video plane with the FILM SIMULATION picker open and closed."""
import hashlib
import json
import struct

import pytest

from decomp.mods.film_sims.xpp.tests import film_camera

availability = film_camera.available()
pytestmark = [pytest.mark.timeout(1800, method='thread'),
              pytest.mark.skipif(availability is not None, reason=availability or '')]
if availability is None:
    pytestmark.append(pytest.mark.ninja_build(film_camera.camera_build()))
WIDTH, HEIGHT = 720, 480
COLOR_UNIT = 0xfff47000
# Color-unit words for the matrix, three curves, chroma, luma and curve widths.
FILM_WORDS = (*range(0x300, 0x318, 4), *range(0x400, 0x4b4, 4), 0x504, 0x508,
              *range(0x540, 0x558, 4), 0xa58, 0xa5c)
SCENE = (64, 32, bytes(v for y in range(32) for x in range(64)
                       for v in (32 + x * 3, 32 + y * 6, 224 - x * 3)))
# Native I.Q. chooser keys. ACROS and MONOCHROME are parent rows, each
# with four filters that can be highlighted and committed separately.
STOCK_CHOICES = (
    ('velvia', 0x03, None), ('astia', 0x01, None),
    ('classic-chrome', 0x0e, None), ('pro-neg-hi', 0x0d, None),
    ('pro-neg-std', 0x0c, None),
    *((f'acros-{key:x}', key, 0x0f) for key in (0x10, 0x12, 0x11, 0x13)),
    *((f'monochrome-{key:x}', key, 0x07) for key in (0x08, 0x0a, 0x09, 0x0b)),
    ('sepia', 0x05, None), ('provia', 0x00, None),
)


def color_words(camera):
    regs = camera.options['xpp_register_blocks']
    states = json.loads(camera.board.native.device_states('xpp-register-block'))
    assert len(states) == len(regs)
    [index] = [i for i, block in enumerate(regs) if block['base'] == COLOR_UNIT]
    return tuple(states[index]['words'].get(str(offset), 0) for offset in FILM_WORDS)


def capture_plane(camera, output, name):
    # The LCD's VIDEO_BUFFER and VIDEO_SIZE select the raw video source
    # independently of the OSD planes carrying the chooser.
    camera.run(50_000_000)
    lcd = json.loads(camera.board.native.device_states('xpp-display-output'))[0]
    words = dict(lcd['words'])
    assert words[0x0] & 1 and words[0x10] == 0x333
    width, height = (words[0x2c] >> 16) + 1, (words[0x2c] & 0xfff) + 1
    assert (width, height) == (WIDTH, HEIGHT)
    plane = camera.read(words[0x30], width * height * 2)
    assert len(set(plane)) > 8, f'{name} is blank or uniform'
    (output / f'{name}.y0y1cbcr').write_bytes(plane)
    digest = hashlib.sha256(plane).hexdigest()
    print(f'{name}: {digest}', flush=True)
    return color_words(camera), digest


def highlight(camera, key):
    rows = camera.table_rows()
    target = rows.index(key)
    for _ in rows:
        cursor = camera.word(film_camera.NODE + 8)
        if cursor == target:
            return
        camera.tap('UP' if cursor > target else 'DOWN')
    pytest.fail(f'cannot highlight film key {key:#x}')


def film_pair(camera, name, key, parent=None):
    camera.open_film_picker()
    if parent is not None:
        highlight(camera, parent)
        camera.step('RIGHT')
        assert camera.word(film_camera.NODE + 4) != film_camera.FSIM_TABLE_ID
    highlight(camera, key)
    preview = capture_plane(camera, camera.root, f'{name}-highlighted')
    camera.step('EXE_M')
    camera.leave_menu()
    committed = capture_plane(camera, camera.root, f'{name}-committed')
    assert camera.system_code() not in film_camera.HUNG_CODES
    return preview, committed


@pytest.fixture(scope='module')
def modified(tmp_path_factory):
    camera = film_camera.boot_camera(tmp_path_factory, 'xt20-film-live-view', sensor_image=SCENE)
    try:
        assert camera.word(camera.symbols['film_choice_status']) == 0
        yield camera
    finally:
        camera.board.close()


def test_added_film_reaches_native_live_view(modified):
    camera = modified
    control, control_plane = capture_plane(camera, camera.root, 'provia-initial')
    planes = set()
    for key, recipe in zip(film_camera.offered(), film_camera.recipes(), strict=True):
        name = recipe['slug']
        (preview, preview_plane), (committed, committed_plane) = film_pair(camera, name, key)
        assert camera.stored_film() == [0] * 3
        assert camera.word(camera.symbols['film_choice_key']) == key
        assert preview == committed != control, name
        programmed = bytes(0x54) + struct.pack('<6I', *preview[:6])
        assert film_camera.matrix(programmed) == recipe['matrix'], name
        assert preview_plane == committed_plane != control_plane, name
        planes.add(committed_plane)
    assert len(planes) == len(film_camera.offered())
    _, restored = film_pair(camera, 'provia-restored', 0)
    assert camera.word(camera.symbols['film_choice_key']) == 0
    assert restored == (control, control_plane)


def test_stock_film_programming_matches_unmodified_card(modified, tmp_path_factory):
    stock = film_camera.boot_camera(tmp_path_factory, 'xt20-stock-live-view',
                                    sensor_image=SCENE, stock=True)
    try:
        expected = {name: film_pair(stock, name, key, parent)
                    for name, key, parent in STOCK_CHOICES}
    finally:
        stock.board.close()
    for name, key, parent in STOCK_CHOICES:
        actual = film_pair(modified, name, key, parent)
        assert actual == expected[name], name
        assert modified.word(modified.symbols['film_choice_key']) == 0
