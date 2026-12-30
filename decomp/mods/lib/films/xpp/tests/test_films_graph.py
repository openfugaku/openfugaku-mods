"""lib/films on the X-T20 2.11 graph board (../README.md): the shared film-sims mod's films are
picked in the native FILM SIMULATION list as extra keys over PROVIA. One strict SD boot, then all
seven built-ins and PROVIA again, in live view:

- the stock film setting stays PROVIA in all three banks;
- the live-view color block takes the film's matrix, chroma and tone slots (Classic Neg.'s
  three curves fill slots 1..3; ETERNA's one curve fills all three, as stock copies it);
- PROVIA restores the stock block.

Emulator evidence only. Needs FUJIMOD_SMAPH_CPU=1."""

import pytest

from decomp.mods.film_sims.xpp.tests import film_camera  # noqa: E402
from decomp.mods.film_sims.xpp.tests.film_camera import HUNG_CODES, available, chroma_store_order, matrix, recipes, tone_slots  # noqa: E402

pytestmark = pytest.mark.timeout(1800, method='thread')

PROVIA, FIRST = 0, 0x20
KEEP_CURVE = 4  # film_xt20.h: preserve the native base film's tone slots


@pytest.fixture(scope='module')
def shared(tmp_path_factory):
    if (reason := available()):
        pytest.skip(reason)
    cam = film_camera.boot_camera(tmp_path_factory, 'xt20-films-shared')
    try:
        assert cam.word(cam.symbols['film_choice_status']) == 0
        stock, stock_bases = cam.block(), {}
        for base in sorted({recipe['base'] for recipe in recipes() if recipe.get('keep', 0) & KEEP_CURVE}):
            _select(cam, cam.stock_film_key(base))
            cam.run(300_000_000)
            assert cam.stored_film() == [base] * 3
            assert cam.word(cam.symbols['film_sims_active']) == 0
            stock_bases[base] = tone_slots(cam.block())
        _select(cam, PROVIA)
        cam.run(300_000_000)
        assert cam.stored_film() == [PROVIA] * 3
        assert tone_slots(cam.block()) == tone_slots(stock)
        yield cam, stock, stock_bases
    finally:
        cam.board.close()


def _select(cam, key):
    """MENU/OK, FILM SIMULATION, then UP/DOWN (bounded) to the row with `key`, MENU/OK. The
    cursor opens on the current choice, an added row included."""
    cam.step('EXE_M')
    assert cam.word(film_camera.NODE + 4) == film_camera.IQ_TABLE_ID
    cam.move_to(cam.table_rows().index(film_camera.IQ_FILM_KEY))
    cam.step('RIGHT')
    assert cam.word(film_camera.NODE + 4) == film_camera.FSIM_TABLE_ID
    rows = cam.table_rows()
    target = rows.index(key)
    print('FSIM rows', [hex(r) for r in rows], 'state', [hex(v) for v in cam.menu_state()], 'target', target)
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


@pytest.mark.parametrize('slug', [
    'eterna', 'classic-neg', 'bleach-bypass', 'nostalgic-neg', 'reala-ace', 'neutral', 'leica-x',
])
def test_a_film_key_reaches_the_live_view_block_over_provia(shared, slug):
    cam, stock, stock_bases = shared
    index, recipe = next((i, r) for i, r in enumerate(recipes()) if r['slug'] == slug)
    block = _pick(cam, FIRST + index)
    assert cam.word(cam.symbols['film_choice_key']) == FIRST + index
    assert cam.word(cam.symbols['film_sims_active']) == index + 1
    assert matrix(block) == recipe['matrix']
    assert chroma_store_order(block) == recipe['chroma']
    curves = [recipe['points'], recipe.get('points2', recipe['points']), recipe.get('points3', recipe['points'])]
    expected = stock_bases[recipe['base']] if recipe.get('keep', 0) & KEEP_CURVE else curves
    assert tone_slots(block) == expected
    assert block != stock


def test_provia_restores_the_stock_block(shared):
    cam, stock, _ = shared
    block = _pick(cam, PROVIA)
    assert cam.word(cam.symbols['film_choice_key']) == 0
    assert cam.word(cam.symbols['film_sims_active']) == 0
    assert matrix(block) == matrix(stock)
    assert tone_slots(block) == tone_slots(stock)
