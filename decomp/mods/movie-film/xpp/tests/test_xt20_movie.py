"""Native X-T20 movie-film selection and still-film independence on a strict graph boot."""
import json
from pathlib import Path

import pytest

MODS = Path(__file__).resolve().parents[3]

from decomp.mods.film_sims.xpp.tests import film_camera  # noqa: E402
from decomp.mods.lib.menu.xpp.tests import xt20_camera  # noqa: E402
from tools import stock_facts

FIRMWARE = 'xt20-211'
MOD = MODS / 'movie-film'
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())['symbols']
BUILD = None
availability = xt20_camera.available()
pytestmark = [pytest.mark.timeout(1800, method='thread'),
              pytest.mark.skipif(availability is not None, reason=availability or '')]
if availability is None:
    from decomp.tools import mod_ninja_xpp
    BUILD = mod_ninja_xpp.Request(
        (MOD, MODS / 'film-sims', MODS / 'card-films', MODS / 'f-log'),
        target=FIRMWARE, region='located-0')
    pytestmark.append(pytest.mark.ninja_build(BUILD))

STOCK_MOVIE_ROWS = (0x05, 0x29, 0x08, 0x09, 0x8a, 0x89, 0x3b)
MOVIE_FILM_ROW = 0x7401
MOVIE_TAB_KEY = 0xc4
MOVIE_TAB_ID = 50
MOVIE_ADC_SOURCE = 1
MOVIE_ADC_LOWER = 14308
MOVIE_ADC_UPPER = 14310
MOVIE_DRIVE = 0x2c
STILL_DRIVE = 0x21
MOVIE_DRIVE_ADDRESS = int(TARGET['movie_drive'], 16)
STILL_FILM_KEY = 0x20
MATRIX_ONLY = [1200, -150, -26, -60, 1110, -26, 10, -200, 1214]
CARD_FILES = {
    'FUJIMOD/FILMS/201ONLYM.JSN': json.dumps({
        'name': 'Matrix only', 'base': 'provia', 'matrix': MATRIX_ONLY}).encode(),
    'FUJIMOD/FILMS/212CNCV3.JSN':
        (MODS / 'card-films' / 'tests' / 'fixtures' / '212CNCV3.JSN').read_bytes(),
}


@pytest.fixture(scope='module')
def movie_camera(tmp_path_factory):
    if (reason := xt20_camera.available()):
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods

    root = tmp_path_factory.mktemp('xt20-movie-film')
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    board, options = xt20_camera.boot_seeded((root / 'card/ffboot.bin').read_bytes(), CARD_FILES)
    facts = json.loads(stock_facts.firmware_file(film_camera.registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    camera = film_camera.Camera(board, facts, options['xpp_adc']['samples'], symbols)
    camera.root = root
    camera.run(400_000_000)
    try:
        for _ in range(40):
            if camera.word(symbols['film_card_shown']) == 2:
                break
            camera.run(100_000_000)
        assert camera.word(symbols['film_card_count']) == 2
        assert camera.word(symbols['film_card_shown']) == 2
        yield camera
    finally:
        board.close()


def preference(camera):
    value = camera.read(camera.symbols['movie_film_preferences'], 64).split(b'\0', 1)[0]
    return value.decode()


def enter_movie_mode(camera):
    lower = camera.cfg(MOVIE_ADC_LOWER)
    upper = camera.cfg(MOVIE_ADC_UPPER)
    camera.board.native.xpp_adc_input('adc', MOVIE_ADC_SOURCE, (lower + upper) // 2)
    camera.board.write_physical(film_camera.POLL_COUNTER, (8).to_bytes(4, 'little'))
    camera.run(150_000_000)
    assert camera.word(MOVIE_DRIVE_ADDRESS) == MOVIE_DRIVE


def open_movie_list(camera):
    camera.step('EXE_M')
    assert camera.word(film_camera.NODE + 4) == film_camera.IQ_TABLE_ID
    camera.step('LEFT')
    tabs = camera.table_rows()
    assert MOVIE_TAB_KEY in tabs
    camera.move_to(tabs.index(MOVIE_TAB_KEY))
    camera.step('RIGHT')
    assert camera.word(film_camera.NODE + 4) == MOVIE_TAB_ID
    rows = camera.table_rows()
    assert rows[:len(STOCK_MOVIE_ROWS)] == list(STOCK_MOVIE_ROWS)
    assert MOVIE_FILM_ROW in rows


def choose_movie_film(camera, choice):
    rows = camera.table_rows()
    row = rows.index(MOVIE_FILM_ROW)
    trace = []
    for _ in range(len(rows) + 2):
        state = camera.menu_state()
        trace.append(state)
        if state[2] == row:
            break
        camera.tap('DOWN' if state[2] < row else 'UP')
    assert camera.word(film_camera.NODE + 8) == row, trace
    camera.step('RIGHT')
    choices = camera.table_rows()
    assert len(choices) == 21  # Same as Stills, 11 stock films, 7 built-ins, 2 loaded card films.
    camera.move_to(choice)
    camera.step('EXE_M')
    assert camera.word(film_camera.NODE + 4) == MOVIE_TAB_ID
    camera.run(300_000_000)


def test_movie_choices_publish_on_movie_mode_and_keep_stills(movie_camera):
    camera = movie_camera
    recipes = film_camera.recipes()
    assert preference(camera) == 'same_as_stills'
    assert camera.word(camera.symbols['film_choice_status']) == 0

    camera.select_film(STILL_FILM_KEY)
    camera.run(300_000_000)
    assert camera.word(camera.symbols['film_choice_key']) == STILL_FILM_KEY
    assert camera.stored_film() == [0, 0, 0]
    camera.shoot()
    still_parameters = camera.still()
    assert film_camera.still_matrix(still_parameters) == recipes[0]['matrix']

    enter_movie_mode(camera)
    camera.run(300_000_000)
    assert camera.word(camera.symbols['film_sims_active']) == 1  # Default follows the still's ETERNA.
    assert film_camera.matrix(camera.block()) == recipes[0]['matrix']

    open_movie_list(camera)
    assert len(camera.table_rows()) == 9

    choose_movie_film(camera, 3)  # Astia, a stock film distinct from the still's ETERNA.
    assert preference(camera) == 'Astia'
    assert camera.word(camera.symbols['film_sims_active']) == 0
    assert camera.word(camera.symbols['film_choice_key']) == STILL_FILM_KEY
    assert camera.stored_film() == [0, 0, 0]
    astia_matrix = film_camera.matrix(camera.block())
    assert astia_matrix != recipes[0]['matrix']

    choose_movie_film(camera, 12)  # ETERNA, an added film selected independently for movies.
    assert preference(camera) == 'Eterna'
    assert camera.word(camera.symbols['film_sims_active']) == 1
    assert film_camera.matrix(camera.block()) == recipes[0]['matrix']

    choose_movie_film(camera, 18)  # The last built-in needs a display and settings name.
    assert preference(camera) == 'Warm Chrome'
    assert film_camera.matrix(camera.block()) == recipes[6]['matrix']

    choose_movie_film(camera, 19)  # First loaded card film, a custom matrix over PROVIA.
    assert preference(camera) == '201ONLYM.JSN'
    assert camera.word(camera.symbols['film_sims_active']) == 0xff
    assert film_camera.matrix(camera.block()) == MATRIX_ONLY
    assert camera.word(camera.symbols['film_choice_key']) == STILL_FILM_KEY
    assert camera.stored_film() == [0, 0, 0]

    camera.leave_menu()
    camera.board.native.xpp_adc_input('adc', MOVIE_ADC_SOURCE, camera.samples[MOVIE_ADC_SOURCE])
    camera.board.write_physical(film_camera.POLL_COUNTER, (8).to_bytes(4, 'little'))
    camera.run(300_000_000)
    assert camera.word(MOVIE_DRIVE_ADDRESS) == STILL_DRIVE
    assert camera.word(camera.symbols['film_choice_key']) == STILL_FILM_KEY
    assert camera.word(camera.symbols['film_sims_active']) == 1
    assert film_camera.matrix(camera.block()) == recipes[0]['matrix']
    still_after_movie = camera.still()
    assert film_camera.still_matrix(still_after_movie) == film_camera.still_matrix(still_parameters)
    assert film_camera.still_tone(still_after_movie) == film_camera.still_tone(still_parameters)
    assert film_camera.still_chroma(still_after_movie) == film_camera.still_chroma(still_parameters)
