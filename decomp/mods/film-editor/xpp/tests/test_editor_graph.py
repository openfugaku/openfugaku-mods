"""Native-input Film Editor, SD card reload, and JPEG development on X-T20 2.11."""
import io
import json
import runpy
import sys
from pathlib import Path

import pytest
from PIL import Image, ImageChops

from decomp.tools import mod_ninja_xpp
from tools import firmware_registry, stock_facts
from tools.sd_boot import xpp_mods
from tools.verify_sd_boot_v1_xpp_emulator import ready_board

MODS = Path(__file__).resolve().parents[3]
FILM_TESTS = MODS / 'film-sims' / 'xpp' / 'tests'
from decomp.mods.film_sims.xpp.tests import film_camera as native  # noqa: E402

LIVE_VIEW = runpy.run_path(str(FILM_TESTS / 'test_live_view.py'))
SCENE, capture_plane = LIVE_VIEW['SCENE'], LIVE_VIEW['capture_plane']
highlight = LIVE_VIEW['highlight']

BUILD = mod_ninja_xpp.Request((MODS / 'film-editor', MODS / 'card-films'),
                             target=native.FIRMWARE, region='located-0')
UNAVAILABLE = native.available()
pytestmark = [
    pytest.mark.timeout(900, method='thread'),
    pytest.mark.skipif(UNAVAILABLE is not None, reason=UNAVAILABLE or ''),
    pytest.mark.ninja_build(BUILD),
]
SEED = 'FUJIMOD/FILMS/213SEED.JSN'
SAVED = 'FUJIMOD/FILMS/200MYFIL.JSN'
FIRST_CARD_KEY = 0x27
SEED_FILM = {
    'name': 'Seed', 'base': 'provia', 'icon': 'velvia', 'author': 'Example',
    'overrides': {'exr2': {'name': 'Seed EXR'}},
}


def wait(camera, done, description):
    for _ in range(160):
        if done():
            return
        camera.run(25_000_000)
    state = camera.read(camera.symbols['FM_filmFiles'], 48).hex()
    pytest.fail(f'{description} did not complete, loader state {state}')


def open_editor(camera):
    camera.step('EXE_M')
    assert camera.menu_state()[1] == native.IQ_TABLE_ID
    rows = camera.table_rows()
    highlight(camera, rows[rows.index(native.IQ_FILM_KEY) + 1])
    camera.step('RIGHT')
    assert camera.menu_state()[1] >= 0x7c00
    return camera.menu_state()[1]


def snapshot(camera, name):
    camera.run(90_000_000)
    assert camera.frame is not None
    _, width, height, rgba = camera.frame
    Image.frombytes('RGBA', (width, height), rgba).save(camera.root / f'{name}.png')


def edit_amount(camera, row, name):
    camera.move_to(row)
    native_page = camera.menu_state()[1]
    camera.step('RIGHT')
    assert camera.menu_state()[1] != native_page
    assert len(camera.table_rows()) == 5
    observed = {}
    for index in (0, 1, 2, 3, 4):
        camera.move_to(index)
        observed[index] = capture_plane(camera, camera.root, f'{name}-{index}')
    assert len(set(observed.values())) == 5
    snapshot(camera, name)
    camera.step('EXE_M')
    assert camera.menu_state()[1] == native_page
    assert capture_plane(camera, camera.root, f'{name}-applied') == observed[4]


def make_camera(directory, ffboot, symbols, files):
    board, options, result = ready_board(native.FIRMWARE, ffboot, 600_000_000,
                                  sensor_image=SCENE, card_files=files)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(firmware_registry.load(native.FIRMWARE), 'facts.json').read_text())['facts']
    camera = native.Camera(board, facts, options['xpp_adc']['samples'], symbols)
    camera.root = directory
    camera.options = options
    return camera


def revision(camera):
    return json.loads(camera.board.native.card_state('sd'))['revision']


def symbol(camera, name):
    return camera.word(camera.symbols[name])


def test_create_preview_save_reload_select_and_cancel(tmp_path):
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    xpp_mods.compose_card(native.FIRMWARE, build, tmp_path / 'card')
    ffboot = (tmp_path / 'card' / 'ffboot.bin').read_bytes()
    files = {SEED: json.dumps(SEED_FILM).encode()}
    camera = make_camera(tmp_path, ffboot, symbols, files)
    try:
        wait(camera, lambda: symbol(camera, 'film_card_shown') == 1, 'initial film load')
        baseline_jpeg = camera.shoot()
        baseline = capture_plane(camera, tmp_path, 'provia')
        camera.step('EXE_M')
        assert camera.menu_state()[1] == native.IQ_TABLE_ID
        camera.move_to(camera.table_rows().index(native.IQ_FILM_KEY))
        snapshot(camera, 'stock-iq')
        camera.step('RIGHT')
        snapshot(camera, 'stock-film-picker')
        camera.leave_menu()
        list_page = open_editor(camera)
        snapshot(camera, 'film-editor')
        camera.step('EXE_M')
        assert camera.menu_state()[1] != list_page
        snapshot(camera, 'my-film')
        before_save = revision(camera)
        edit_amount(camera, 0, 'shadow-tone')
        edit_amount(camera, 1, 'highlight-tone')
        edit_amount(camera, 2, 'saturation')
        edited = capture_plane(camera, tmp_path, 'edited')
        assert edited != baseline
        assert camera.stored_film() == [0] * 3
        assert symbol(camera, 'film_choice_key') == 0
        assert revision(camera) == before_save
        camera.move_to(3)
        camera.press('EXE_M', until=lambda: not camera.menu_open())
        assert not camera.menu_open()
        assert capture_plane(camera, tmp_path, 'full-screen-preview') == edited
        snapshot(camera, 'full-screen-preview')
        open_editor(camera)
        camera.step('EXE_M')
        camera.move_to(4)
        camera.press('EXE_M', after=100_000_000)
        wait(camera, lambda: symbol(camera, 'film_card_shown') == 2, 'saved film reload')
        saved = bytes(camera.board.native.card_read('sd', SAVED))
        film = json.loads(saved)
        assert film['name'] == 'MY FILM' and film.get('base', 'provia') == 'provia'
        tone = film['tone_curve']['combined']['points']
        assert tone == sorted(tone) and tone[10] > 4753
        assert film['chroma'] == [1506, 1958, -58, 155]
        snapshot(camera, 'saved')
        camera.leave_menu()
        assert capture_plane(camera, tmp_path, 'provia-restored') == baseline
        camera.step('EXE_M')
        assert camera.menu_state()[1] == native.IQ_TABLE_ID
        highlight(camera, native.IQ_FILM_KEY)
        camera.step('RIGHT')
        assert camera.menu_state()[1] == native.FSIM_TABLE_ID
        highlight(camera, FIRST_CARD_KEY)
        camera.step('EXE_M')
        camera.leave_menu()
        assert symbol(camera, 'film_choice_key') == FIRST_CARD_KEY
        assert capture_plane(camera, tmp_path, 'selected')[1] == edited[1]
        developed = camera.shoot()
        assert native.still_tone(camera.still()) == tone
        assert native.chroma_store_order(camera.block()) == film['chroma']
        with Image.open(io.BytesIO(baseline_jpeg)) as before, Image.open(io.BytesIO(developed)) as after:
            assert ImageChops.difference(before.convert('RGB'), after.convert('RGB')).getbbox()
        assert camera.system_code() not in native.HUNG_CODES
    finally:
        camera.board.close()

    # A fresh stock boot reloads the exact saved document. An edit of this
    # existing film, canceled at the native CANCEL row, leaves its bytes and
    # the native SD card's mutation revision unchanged.
    camera = make_camera(tmp_path, ffboot, symbols, {**files, SAVED: saved})
    try:
        assert bytes(camera.board.native.card_read('sd', SAVED)) == saved
        wait(camera, lambda: symbol(camera, 'film_card_shown') == 2, 'film reload after boot')
        open_editor(camera)
        camera.move_to(1)
        camera.step('EXE_M')
        original = capture_plane(camera, tmp_path, 'reloaded')
        before_cancel = revision(camera)
        camera.move_to(2)
        camera.step('RIGHT')
        camera.move_to(0)
        assert capture_plane(camera, tmp_path, 'canceled-candidate') != original
        camera.step('DISP_B')
        assert capture_plane(camera, tmp_path, 'popup-restored') == original
        camera.move_to(5)
        camera.step('EXE_M')
        camera.leave_menu()
        assert revision(camera) == before_cancel
        assert bytes(camera.board.native.card_read('sd', SAVED)) == saved

        # Saving an existing film updates its own ID and active processor
        # fields while preserving the portable document and inactive layer.
        open_editor(camera)
        camera.move_to(2)
        camera.step('EXE_M')
        camera.move_to(2)
        camera.step('RIGHT')
        camera.move_to(3)
        camera.step('EXE_M')
        camera.move_to(4)
        jobs = symbol(camera, 'FM_cardioJobs')
        camera.press('EXE_M', after=100_000_000)
        wait(camera, lambda: symbol(camera, 'FM_cardioJobs') >= jobs + 3 and
             not symbol(camera, 'FM_cardioActive'), 'existing film save and reload')
        updated = json.loads(bytes(camera.board.native.card_read('sd', SEED)))
        assert updated == {
            **SEED_FILM,
            'overrides': {**SEED_FILM['overrides'], 'xprocessor-pro': {'chroma': [1291, 1678, -50, 133]}},
        }
        camera.leave_menu()
    finally:
        camera.board.close()
