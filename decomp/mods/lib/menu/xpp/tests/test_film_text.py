"""A declared XPP_MENU_TEXT with newlines draws its lines one pitch apart in the
stock FILM SIMULATION picker (fixture `text_camera`, a card built from the FILM
TEXT test mod alone).

The picker's description box shows a row's 12-word resource record: word 2 is the
film's name, word 3 its description. The test mod points row 5's (PRO Neg. Std)
word 3 at a three-line declaration, and the library's osd_line_object_draw hook
draws each line itself. The control is the row above (PRO Neg. Hi, an unmodified
stock description), whose three lines stock draws one pitch apart. Both rows must
show three text bands at the same y: a single band is the overprint of the tool's
first bug (every line at the first line's position).
"""
import json
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

ASPECT_TESTS = Path(__file__).resolve().parents[3] / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, available  # noqa: E402
from tools import stock_facts

FIRMWARE = 'xt20-211'
MOD = Path(__file__).resolve().parent / 'film_text_test'
NODE = 0x113a880              # the menu state block: +0 table, +8 cursor row, +0x10 row count, +0x850 open
FSIM_TABLE = 0xe873c0         # RECMENU_FSIM_TBL (ID 187): the picker's rows and description box
STOCK_ROW, MOD_ROW = 4, 5     # PRO Neg. Hi (three stock lines), PRO Neg. Std (the mod's text)
PITCH = 30                    # the description text's line pitch (object +0x30)
TEXT_X, TEXT_Y = (225, 500), (265, 365)   # the description box's text area in the 720 x 480 frame


@pytest.fixture(scope='session')
def text_camera(tmp_path_factory):
    reason = available()
    if reason is not None:
        pytest.skip(reason)
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('xt20-film-text')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((MOD,), target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    board, options, result = verify.ready_board(
        FIRMWARE, (root / 'card/ffboot.bin').read_bytes(), 600_000_000,
        settle_instructions=400_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.root = root
    cam.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    cam.frame = board.latest_frames.get(0)
    yield cam
    board.close()


def menu_state(camera):
    return [camera.word(NODE + offset) for offset in (0, 4, 8, 0x10)] + [camera.word(NODE + 0x850) & 0xff]


def step(camera, key, hold=15_000_000):
    before = menu_state(camera)
    camera.press(key, hold=hold, until=lambda: menu_state(camera) != before)


def tap(camera, key):
    step(camera, key, hold=9_000_000)


def move_to(camera, row):
    for _ in range(30):
        if camera.word(NODE + 8) == row:
            return
        tap(camera, 'DOWN')
        camera.run(60_000_000)
    assert camera.word(NODE + 8) == row


def settle(camera, name):
    """Run until the LCD shows a new frame, then save it."""
    sequence = camera.frame[0]
    for _ in range(4):
        camera.run(100_000_000)
        if camera.frame[0] != sequence:
            break
    camera.save(camera.root / name)


def text_bands(camera):
    """The description box's text lines as y ranges: runs of rows holding dark pixels."""
    _, width, _, rgba = camera.frame
    hits = []
    for y in range(*TEXT_Y):
        dark = 0
        for x in range(*TEXT_X):
            offset = 4 * (y * width + x)
            if sum(rgba[offset:offset + 3]) < 400:          # scanout is BGRA; dark text on the white box
                dark += 1
        hits.append(dark >= 4)
    found, start = [], None
    for y, has in zip(range(*TEXT_Y), hits):
        if has and start is None:
            start = y
        elif not has and start is not None:
            found.append((start, y - 1))
            start = None
    if start is not None:
        found.append((start, TEXT_Y[1] - 1))
    return found


@pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')
def test_a_three_line_text_draws_one_pitch_apart(text_camera):
    camera = text_camera
    # MENU/OK opens the I.Q. page; FILM SIMULATION is its fourth row (PIXEL, QUALITY, RAWTYPE, FILM_SIM).
    step(camera, 'EXE_M')
    for _ in range(3):
        tap(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == FSIM_TABLE
    camera.run(300_000_000)

    move_to(camera, MOD_ROW)
    settle(camera, 'film-text-mod-row.png')
    mod = text_bands(camera)
    move_to(camera, STOCK_ROW)
    settle(camera, 'film-text-stock-row.png')
    stock = text_bands(camera)

    assert len(stock) == 3, stock                  # the control: stock's own three description lines
    assert len(mod) == 3, mod                      # the mod's three lines, not one overprint
    assert [start for start, _ in mod] == [start for start, _ in stock], (mod, stock)
    assert [mod[i + 1][0] - mod[i][0] for i in range(2)] == [PITCH, PITCH], mod
