"""The X70 TONE CURVE screen on the X-T20 through Focal's I.Q. list (`XPP_TONE_CURVE_SCREEN`).

One Focal card (fujimod, controls, focalized-ui, film-sims, tone-curve, tone-steps) with a
synthetic gradient sensor scene, so live view's highlight/shadow stage changes measurably (the
LCD's raw video plane, the same source film-sims' live-view test reads). Focal's I.Q. list hands
the row to stock (lib/menu's item row with `.activate`), stock runs the item's screen, and
MENU/OK returns to Focal's menu at the row.

Tests start from the shooting screen: the helper closes anything a previous test left open.
"""
import json
import struct

import pytest

from decomp.mods.tone_curve.xpp.tests import tone_board as board
from tools import firmware_registry as registry

pytestmark = pytest.mark.skipif(board.available() is not None, reason=board.available() or '')

TONE_CURVE = board.ROOT / 'decomp/mods/tone-curve'
MODULES = ('fujimod', 'controls', 'focalized-ui', 'film-sims', 'tone-curve', 'tone-steps')
SCENE = (64, 32, bytes(v for y in range(32) for x in range(64)
                       for v in (x * 4, y * 8, 255 - x * 4)))
LCD_LAG = 320_000_000


def build_and_boot(root, scene=None):
    from tools.sd_boot import xpp_availability, xpp_mods
    from tools.emulator.prepare.xpp import card_definition
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from decomp.mods.sd_volume_name.xpp.tests.card_camera import Camera, declared_clock
    directories = [xpp_availability.build_directory(name, board.FIRMWARE) for name in MODULES]
    image = root / 'mod-image'
    xpp_mods.request_build(board.FIRMWARE, directories, image)
    manifest = json.loads((image / 'manifest.json').read_text())
    xpp_mods.compose_card(board.FIRMWARE, image, root / 'card')
    ffboot = (root / 'card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(
        resolve_boot(board.FIRMWARE), ffboot, storage_profile='profile',
        camera_settings={'setup': 'done', 'language': 'en'}, sensor_image=scene)
    fact_dir = registry.load(board.FIRMWARE)['_dir']
    facts = json.loads((fact_dir / 'facts.json').read_text())['facts']
    cam_board = make_board(definition, assets)
    cam_board.__enter__()
    cam_board.set_execution_policy('exact')
    camera = Camera(cam_board, options, facts, declared_clock(board.FIRMWARE, ffboot))
    camera.symbols = {name: int(value, 0) for name, value in manifest['symbols'].items()}
    mode = facts['ui_mode']['value']
    for _ in range(90):
        cam_board.run(10_000_000)
        assert cam_board.failure is None, cam_board.failure
        if cam_board.read_memory(mode, 1, 0)[0] == facts['ui_modes']['value']['rec']:
            break
    else:
        raise AssertionError('the card did not reach REC')
    board.settle(camera)
    camera.root = root
    return camera


# ---- Focal navigation ------------------------------------------------------------------------
def focal(camera):
    return struct.unpack('<16I', bytes(camera.board.read_physical(
        camera.symbols['FM_XppFocal_menuState'], 64)))


def tone(camera):
    fields = ('open selected labelled started value0 value1 initial0 initial1 published0 published1 '
              'shown0 shown1 locked0 locked1 opens keys changes applies flushes skipped refused '
              'relabels redraws oks cancels closes onscreen owned draws objects leaves halfs passes '
              'requests publishes held').split()
    values = struct.unpack(f'<{len(fields)}i', bytes(camera.board.read_physical(
        camera.symbols['tone_curve'], 4 * len(fields))))
    return dict(zip(fields, values))


def menu_state(camera):
    return [camera.word(board.NODE + offset) for offset in (0, 4, 8, 0x10)] + \
           [camera.word(board.NODE + 0x850) & 0xff]


def image_rows(camera):
    keys = []
    address = camera.symbols['xpp_menu_entries_image_rows']
    for index in range(64):
        key = struct.unpack('<I', bytes(camera.board.read_physical(address + 8 * index, 4)))[0]
        if key == 0x7ffffffe:
            break
        keys.append(key)
    return keys


def tone_row(camera):
    """The prepared I.Q. row whose label (lib/menu's TAG | index) is TONE CURVE."""
    resources = camera.symbols['xpp_menu_image_resources']
    labels = camera.symbols['xpp_menu_labels']
    for index in range(len(image_rows(camera))):
        word = struct.unpack('<I', bytes(camera.board.read_physical(resources + index * 48 + 4, 4)))[0]
        if word & 0xff000000 != 0xfe000000:
            continue
        data = bytes(camera.board.read_physical(labels + (word & 0xffffff) * 32, 32)).split(b'\0')[0]
        if data == b'TONE CURVE':
            return index
    raise AssertionError('no TONE CURVE row')


def open_via_focal(camera):
    for _ in range(12):
        if menu_state(camera)[4]:
            break
        camera.press('EXE_M', after=60_000_000)
        camera.run(LCD_LAG)
    state = focal(camera)
    if not state[3]:
        camera.press('LEFT', after=60_000_000)
        camera.run(60_000_000)
    for _ in range(16):
        if focal(camera)[0] == 0:
            break
        camera.press('UP' if focal(camera)[0] > 0 else 'DOWN', after=40_000_000)
    if focal(camera)[3]:
        camera.press('RIGHT', after=60_000_000)
        camera.run(60_000_000)
    row = tone_row(camera)
    for _ in range(40):
        if focal(camera)[9] == row:
            break
        camera.press('DOWN' if focal(camera)[9] < row else 'UP', after=40_000_000)
        camera.run(20_000_000)
    assert focal(camera)[9] == row, focal(camera)
    camera.press('EXE_M', after=100_000_000)
    for _ in range(40):
        if tone(camera)['open']:
            break
        camera.run(20_000_000)
    camera.run(300_000_000)
    return row


def leave_all(camera):
    if tone(camera)['open']:
        camera.press('DISP_B', after=100_000_000)
        camera.run(300_000_000)
    for _ in range(6):
        if not menu_state(camera)[4]:
            return
        camera.press('DISP_B', after=100_000_000)
        camera.run(150_000_000)


def plane(camera):
    """The LCD's raw video plane: the live image, without the OSD objects."""
    states = json.loads(camera.board.native.device_states('xpp-display-output'))
    words = {int(k): v for k, v in dict(states[0]['words']).items()}
    assert words.get(0, 0) & 1
    width, height = (words[0x2c] >> 16) + 1, (words[0x2c] & 0xfff) + 1
    data = bytes(camera.board.read_memory(words[0x30], width * height * 2, 0))
    y = sorted(data[0::2])
    return data, y


def keys(camera):
    return board.byte(camera, board.HIGHLIGHT_KEY), board.byte(camera, board.SHADOW_KEY)


@pytest.fixture(scope='module')
def camera(tmp_path_factory):
    cam = build_and_boot(tmp_path_factory.mktemp('tone-screen'), scene=SCENE)
    yield cam
    cam.board.close()


def test_live_view_follows_the_screen(camera):
    leave_all(camera)
    row = tone_row(camera)
    open_via_focal(camera)
    assert tone(camera)['open'] == 1
    data, y = plane(camera)
    before = bytes(data)
    for _ in range(8):                       # 0 -> +4 in 0.5 steps
        camera.press('UP', after=40_000_000)
    camera.run(500_000_000)
    assert tone(camera)['value0'] == 8
    after, y_after = plane(camera)
    assert tone(camera)['publishes'] > 0
    assert after != before, 'the live video plane did not follow HIGHLIGHT +4'
    assert sum(y_after) / len(y_after) > sum(y) / len(y)


def test_limits_are_stock_plus_four_and_minus_two(camera):
    leave_all(camera)
    tone_row(camera)
    open_via_focal(camera)
    for _ in range(20):
        camera.press('DOWN', after=30_000_000)
    camera.run(300_000_000)
    assert tone(camera)['value0'] == -4
    for _ in range(34):
        camera.press('UP', after=30_000_000)
    camera.run(300_000_000)
    assert tone(camera)['value0'] == 8


def test_keep_returns_to_focals_row(camera):
    leave_all(camera)
    row = tone_row(camera)
    open_via_focal(camera)
    camera.press('UP', after=60_000_000)
    camera.run(200_000_000)
    assert keys(camera)[0] == 4              # +0.5 keeps stock's 0
    camera.press('EXE_M', after=100_000_000)
    camera.run(400_000_000)
    assert tone(camera)['open'] == 0
    assert menu_state(camera)[4] == 1
    assert focal(camera)[0] == 0 and focal(camera)[9] == row
    assert tone(camera)['oks'] == 1


def test_disp_back_restores(camera):
    leave_all(camera)
    open_via_focal(camera)
    initial = keys(camera)
    camera.press('RIGHT', after=60_000_000)
    camera.press('UP', after=60_000_000)
    camera.run(200_000_000)
    assert keys(camera)[1] != initial[1] or tone(camera)['value1'] != 0
    cancels = tone(camera)['cancels']
    camera.press('DISP_B', after=100_000_000)
    camera.run(400_000_000)
    assert tone(camera)['open'] == 0
    assert tone(camera)['cancels'] == cancels + 1
    assert keys(camera) == initial


def test_half_press_keeps(camera):
    leave_all(camera)
    open_via_focal(camera)
    before = tone(camera)['value0']
    camera.press('UP' if before < 8 else 'DOWN', after=60_000_000)
    camera.run(200_000_000)
    expected = before + 1 if before < 8 else before - 1
    halfs = tone(camera)['halfs']
    board.gpio(camera, 0, 0, False)          # S1
    camera.run(30_000_000)
    board.gpio(camera, 0, 0, True)
    camera.run(400_000_000)
    assert tone(camera)['open'] == 0
    assert tone(camera)['halfs'] == halfs + 1
    assert tone(camera)['value0'] == expected


def test_half_step_is_saved_on_the_card(camera):
    leave_all(camera)
    open_via_focal(camera)
    camera.press('RIGHT', after=60_000_000)
    camera.press('UP', after=60_000_000)
    camera.run(200_000_000)
    camera.press('EXE_M', after=100_000_000)
    camera.run(400_000_000)
    leave_all(camera)
    camera.run(1_000_000_000)
    settings = board.card_files(camera)['FUJIMOD/SETTINGS.JSN']
    document = json.loads(settings)
    assert document['tone-steps']['shadow_tenths'] == 5, document
    assert keys(camera)[1] == 4
