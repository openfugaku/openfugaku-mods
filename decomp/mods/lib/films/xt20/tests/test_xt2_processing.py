"""lib/films/xt20's processing on the X-T2 4.41 (target header xt2-441.h): with the test mod's selection (PROVIA builds take
Classic Neg.), a still's colour block holds the recipe's matrix, chroma and three tone curves;
without the mod it holds PROVIA's stock rows.

The camera is the shared X-Processor Pro walkthrough driver (emulator.viewer.xpp) booted from
the test mod's card: native inputs only, no guest memory written. The colour block is the one
colour_unit_block_apply 0x15c55f8 writes (X-T20 0x1a52198, read by film-sims-x100f's tests).
Emulated JPEGs come from a colour unit that does not model these stages, so only the block
is compared.
"""
import contextlib
import json
import struct
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

FIRMWARE = 'xt2-441'
HERE = Path(__file__).resolve().parent
RECIPES = HERE.parents[3] / 'lib/films/xt20/films.generated.json'   # the X-T20 recipes the X-T2 uses
BLOCK, BLOCK_BYTES = 0x1ac8538, 0x320
PROVIA_MATRIX = [1033, -87, 78, -72, 1155, -59, 76, -275, 1223]    # stock matrix row 0
VOLUME_TESTS = HERE.parents[3] / 'sd-volume-name/xpp/tests'

from decomp.mods.sd_volume_name.xpp.tests import card_camera  # noqa: E402


def _unavailable():
    reason = card_camera.available()
    if reason:
        return reason
    if not registry.source_path(registry.load(FIRMWARE)).is_file():
        return 'X-T2 4.41 firmware is not provisioned'
    return None


pytestmark = [pytest.mark.skipif(_unavailable() is not None, reason='needs xt2-441 and Arm GNU 13.2.Rel1'),
              pytest.mark.timeout(1800, method='thread')]


class Guide:
    """The guide surface take_photo reports to, without a recording."""
    report = {'fixtures': []}

    def input(self, *arguments):
        return 0

    def frame(self, *arguments):
        pass

    def action(self):
        return contextlib.nullcontext()


@pytest.fixture(scope='module')
def card(tmp_path_factory):
    """The test mod's card: (ELF symbols, ffboot bytes)."""
    from elftools.elf.elffile import ELFFile
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('films-xt20-xt2')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((HERE / 'xt2_probe',), target=FIRMWARE, region='located-0'))
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    with (build / 'mods.elf').open('rb') as stream:
        symbols = {symbol.name: symbol['st_value']
                   for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if symbol.name}
    return symbols, (root / 'card/ffboot.bin').read_bytes()


def s13(value):
    value &= 0x1fff
    return value - 0x2000 if value & 0x1000 else value


def still_block(tmp_path, ffboot, symbols=None):
    """One still; the colour block it built and, with the mod, its diagnostic words."""
    from emulator.viewer.xpp.walkthrough import XppCamera
    from tools.walkthroughs.stock.inventory import StockInventory

    inventory = StockInventory(FIRMWARE)
    cam = XppCamera(inventory, tmp_path, catalog=inventory.camera_catalog, ffboot=ffboot)
    board = cam.board
    try:
        cam.guide = Guide()
        cam._start_tick = board.virtual_ticks
        cam.take_photo()
        assert board.failure is None
        block = bytes(board.read_memory(BLOCK, BLOCK_BYTES, 0))
        words = {name: struct.unpack('<I', bytes(board.read_memory(address, 4, 0)))[0]
                 for name, address in (symbols or {}).items() if name.startswith('film_sims_')}
        return block, words
    finally:
        board.close()


def matrix(block):
    words = struct.unpack_from('<12H', block, 0x54)
    return [s13(words[i]) for i in (0, 1, 2, 4, 5, 6, 8, 9, 10)]


def chroma_store_order(block):
    b = [s13(v) for v in struct.unpack_from('<4H', block, 0x124)]
    return [b[0], b[2], b[1], b[3]]


def tone_slots(block):
    return [[w & 0x3fff for w in struct.unpack_from('<28H', block, at)] for at in (0x6c, 0xa8, 0xe4)]


def test_stock_still_keeps_provia(tmp_path):
    block, _ = still_block(tmp_path, None)
    assert matrix(block) == PROVIA_MATRIX


def test_selected_recipe_reaches_the_colour_block(card, tmp_path):
    symbols, ffboot = card
    recipe = json.loads(RECIPES.read_text())['films'][1]
    assert recipe['name'] == 'Classic Neg.' and 'points2' in recipe
    block, words = still_block(tmp_path, ffboot, symbols)
    assert words['film_sims_active'] == 2
    assert words['film_sims_applied'] > 0
    assert matrix(block) == recipe['matrix']
    assert chroma_store_order(block) == recipe['chroma']
    assert tone_slots(block) == [recipe['points'], recipe['points2'], recipe['points3']]
