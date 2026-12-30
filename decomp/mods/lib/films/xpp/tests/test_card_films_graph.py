"""card-films on the X-T20 2.11 graph board (../cards.c, ../choice.c): two card films on the SD card
before one strict SD boot of the shared card-films mod:

- 201ONLYM.JSN: base PROVIA, only a matrix: chroma, curve and bands keep PROVIA's stock result;
- 212CNCV3.JSN (card-films' fixture): matrix, chroma and a curve on other segment widths,
  refitted onto the X-T20's standard segments.

The loader loads both at idle REC. The FILM SIMULATION list then shows the seven added films and
two card rows (0x27, 0x28), with the other eight entries hidden. Each card row reaches the live-view color
block over PROVIA (the stock film setting stays PROVIA), and PROVIA restores the stock block.

Emulator evidence only. Needs FUJIMOD_SMAPH_CPU=1."""
import json
import struct
from pathlib import Path

import pytest

from decomp.mods.film_sims.xpp.tests import film_camera  # noqa: E402
from decomp.mods.film_sims.xpp.tests.film_camera import HUNG_CODES, available, chroma_store_order, matrix, tone_slots  # noqa: E402
from tools import stock_facts

pytestmark = pytest.mark.timeout(1800, method='thread')
MODS = Path(__file__).resolve().parents[4]

PROVIA, CARDS = 0, 0x27
FIXTURE = MODS / 'card-films' / 'tests' / 'fixtures' / '212CNCV3.JSN'
MATRIX_ONLY = [1200, -150, -26, -60, 1110, -26, 10, -200, 1214]
FILES = {
    'FUJIMOD/FILMS/201ONLYM.JSN': json.dumps({'name': 'Matrix only', 'base': 'provia',
                                              'matrix': MATRIX_ONLY}).encode(),
    'FUJIMOD/FILMS/212CNCV3.JSN': FIXTURE.read_bytes(),
}
RECIPE_BYTES, POINTS = 224, 54      # struct xt20_film_recipe: size and points offset


@pytest.fixture(scope='module')
def cards(tmp_path_factory):
    if (reason := available()):
        pytest.skip(reason)
    from tools import firmware_registry as registry
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    from decomp.mods.lib.menu.xpp.tests.xt20_camera import boot_seeded
    root = tmp_path_factory.mktemp('xt20-card-films')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((MODS / 'card-films',), target=film_camera.FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(film_camera.FIRMWARE, build, root / 'card')
    board, options = boot_seeded((root / 'card/ffboot.bin').read_bytes(), FILES)
    facts = json.loads(stock_facts.firmware_file(registry.load(film_camera.FIRMWARE), 'facts.json').read_text())['facts']
    cam = film_camera.Camera(board, facts, options['xpp_adc']['samples'],
                             {name: int(value, 16) for name, value in manifest['symbols'].items()})
    cam.root = root
    for _ in range(40):                 # the loader's ticks (300 ms) at idle REC, then the row update
        cam.run(100_000_000)
        if cam.word(cam.symbols['film_card_shown']) == 2:
            break
    stock = cam.block()
    yield cam, stock
    board.close()


def word(cam, name):
    return cam.word(cam.symbols[name])


LOADER = ('state', 'ticks', 'busy_ticks', 'listed', 'seen', 'candidates', 'next',
          'loaded', 'duplicates', 'rejected', 'last_error', 'last_rejected_id')


def loader(cam):
    """lib/films/files's status words (FM_filmFiles) and the idle gate's inputs."""
    values = struct.unpack(f'<{len(LOADER)}i', cam.read(cam.symbols['FM_filmFiles'], 4 * len(LOADER)))
    state = dict(zip(LOADER, values))
    target = json.loads((MODS / 'targets' / 'xt20-211.json').read_text())['symbols']
    for name in ('ui_mode', 'ui_capture_state', 'ui_capture_block', 'raw_backup_flag', 'menu_open'):
        state[name] = cam.read(int(target[name], 16), 1)[0]
    state['cardio_active'] = cam.word(cam.symbols['FM_cardioActive'])
    return state


def card_points(cam, slot):
    at = cam.symbols['film_card_recipes'] + RECIPE_BYTES * slot + POINTS
    return list(struct.unpack('<28H', cam.read(at, 56)))


def _select(cam, key):
    """MENU/OK, FILM SIMULATION, UP/DOWN (bounded) to the row with `key`, MENU/OK."""
    cam.step('EXE_M')
    assert cam.word(film_camera.NODE + 4) == film_camera.IQ_TABLE_ID
    cam.move_to(cam.table_rows().index(film_camera.IQ_FILM_KEY))
    cam.step('RIGHT')
    assert cam.word(film_camera.NODE + 4) == film_camera.FSIM_TABLE_ID
    rows = cam.table_rows()
    target = rows.index(key)
    for _ in range(len(rows)):
        cursor = cam.word(film_camera.NODE + 8)
        if cursor == target:
            break
        cam.tap('UP' if cursor > target else 'DOWN')
    assert cam.word(film_camera.NODE + 8) == target, [hex(v) for v in cam.menu_state()]
    cam.step('EXE_M')
    cam.leave_menu()


def _pick(cam, key):
    _select(cam, key)
    cam.run(300_000_000)
    assert cam.system_code() not in HUNG_CODES
    assert cam.stored_film() == [PROVIA] * 3
    return cam.block()


def test_both_card_films_load_and_show_two_rows(cards):
    cam, _ = cards
    assert word(cam, 'film_choice_status') == 0
    assert word(cam, 'film_card_count') == 2, json.dumps(loader(cam))
    assert word(cam, 'film_card_shown') == 2, json.dumps([word(cam, 'film_card_show_refusals'), loader(cam)])
    assert word(cam, 'film_card_refits') >= 1           # 212's widths are not the standard ones
    assert word(cam, 'xpp_menu_stock_status') == 0
    cam.step('EXE_M')
    cam.move_to(cam.table_rows().index(film_camera.IQ_FILM_KEY))
    cam.step('RIGHT')
    rows = cam.table_rows()
    cam.leave_menu()
    assert rows[-9:] == list(range(0x20, 0x29)), [hex(r) for r in rows]


def test_a_matrix_only_card_film_keeps_provias_other_groups(cards):
    cam, stock = cards
    block = _pick(cam, CARDS)
    assert word(cam, 'film_choice_key') == CARDS
    assert word(cam, 'film_sims_active') == 0xff
    assert matrix(block) == MATRIX_ONLY
    assert chroma_store_order(block) == chroma_store_order(stock)
    assert tone_slots(block) == tone_slots(stock)


def test_a_refitted_card_film_reaches_the_block(cards):
    cam, stock = cards
    film = json.loads(FIXTURE.read_text())
    block = _pick(cam, CARDS + 1)
    assert word(cam, 'film_choice_key') == CARDS + 1
    assert matrix(block) == film['matrix']
    assert chroma_store_order(block) == film['chroma']
    points = card_points(cam, 1)
    assert points != film['tone_curve']['combined']['points']
    assert tone_slots(block) == [points] * 3            # one curve: stock copies slot 1
    assert block != stock


def test_provia_restores_the_stock_block(cards):
    cam, stock = cards
    block = _pick(cam, PROVIA)
    assert word(cam, 'film_choice_key') == 0
    assert word(cam, 'film_sims_active') == 0
    assert matrix(block) == matrix(stock)
    assert tone_slots(block) == tone_slots(stock)
