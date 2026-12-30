"""The permanent arena claim on a booted X70."""
import struct
import sys
from pathlib import Path

import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from emulator.browser_factory import make_board
from emulator.testbed.guest_calls import guest_call
from tools.continue_rec_scanout import load_profile


def word(board, address):
    return int.from_bytes(bytes(board.read_memory(address, 4, cpu_id=0)), 'little')


def permits(board, stock, handle):
    """Take every available permit, then give them back."""
    taken = 0
    while guest_call(board, stock['dispatch_wait_reserved_timed'], handle, 0) == 0:
        taken += 1
        assert taken <= 200
    for _ in range(taken):
        assert guest_call(board, stock['dispatch_signal_reserved_wait'], handle) == 0
    return taken


@pytest.mark.timeout(600)
def test_rec_boot_claims_the_arena():
    build = modtest.runtime(str(LIB / 'tests/probe'))
    manifest = modtest.load_manifest(build)
    profile = ROOT / 'tools/bringup/configurations/emulator/x70-110-rec/overlays/x70-110-recorded-rec.json'
    board = make_board(**load_profile(profile, make_board))
    try:
        board.run(25_002_000, pause_after=25_000_000)
        assert not board.failure, board.failure
        board.run(40_002_000, pause_after=65_000_000)
        assert not board.failure, board.failure
        symbols = modtest.install_runtime(board, build)
        stock = modtest.mod.build.read_symbols('app')

        relocation, = [row for row in manifest['words']
                        if row['mod'] in ('fixed-memory-probe', 'lib-fixed-memory') and row['kind'] == 'word']
        descriptor = int(relocation['address'], 16)
        assert (int(relocation['old'], 16), int(relocation['new'], 16)) == (0x5B49B660, 0x475B4000)
        assert word(board, descriptor) == 0x475B4000

        guest_call(board, stock['record_select_object_group_set'], 0)
        row = bytes(board.read_memory(stock['record_group_reservations'] + 34 * 26, 26, cpu_id=0))
        bits = [index * 8 + bit for index, byte in enumerate(row)
                for bit in range(8) if byte & (0x80 >> bit)]
        assert bits == [64, 65, 66, 67]
        assert permits(board, stock, 133) == 84

        arena = guest_call(board, symbols['FM_fixedArena'])
        assert struct.unpack('<3I', bytes(board.read_memory(arena, 12, cpu_id=0))) == (
            0x1C229D60, 0x968C80, 0)
        assert guest_call(board, symbols['FM_Test_arenaFaults']) == 0

        guest_call(board, symbols['FM_Test_fillArena'])
        assert guest_call(board, symbols['FM_Test_checkArena']) == 0
        for selected in (0, 1, 2, 5, 6, 7, 8, 9):
            guest_call(board, stock['record_select_object_group_set'], selected)
            assert guest_call(board, symbols['FM_Test_checkArena']) == 0, selected
        guest_call(board, stock['record_select_object_group_set'], 0)
        assert guest_call(board, symbols['FM_Test_checkArena']) == 0
    finally:
        board.close()
