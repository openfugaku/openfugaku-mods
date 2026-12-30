"""Stock capture steps with the arena filled by the probe, without Focal."""
import os
import sys
import tempfile
from pathlib import Path

import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]

os.environ.setdefault('FUJIMOD_DMP_CPU', '0')
os.environ.setdefault('FUJIMOD_SMAPH_CPU', '0')

from decomp.mods.lib.tests import modtest
from emulator.testbed.guest_calls import guest_call
from emulator.viewer.x70_110.walkthrough import X70Camera
from fujimod.walkthroughs import Guide
from tools.walkthroughs.stock.inventory import StockInventory



@pytest.mark.timeout(1800)
def test_still_and_burst_leave_the_arena_intact():
    build = modtest.runtime(str(LIB / 'tests/probe'))
    from fujimod.emulator import prepare_host_gpu
    prepare_host_gpu()
    inventory = StockInventory('x70-110')
    catalog = inventory.camera_catalog
    output = Path(tempfile.mkdtemp(prefix='fixed-memory-probe-'))
    camera = X70Camera(inventory, output, catalog=catalog,
                       board_profile=None, fail_on_frame_miss=False)
    guide = Guide(None, output / 'guide', identity={}, title='fixed arena probe')
    guide.camera = camera
    try:
        camera.start_recording(guide)
        symbols = modtest.install_runtime(camera.board, build)
        stock = modtest.mod.build.read_symbols('app')
        board = camera.board

        # Stock selects resource sets during boot; this claim makes the arena
        # ours before the first capture allocation.
        guest_call(board, stock['record_select_object_group_set'], 0)
        guest_call(board, symbols['FM_Test_fillArena'])
        assert guest_call(board, symbols['FM_Test_checkArena']) == 0

        camera.take_photo()
        assert guest_call(board, symbols['FM_Test_checkArena']) == 0
        camera.take_photo()
        assert guest_call(board, symbols['FM_Test_checkArena']) == 0
        assert guest_call(board, symbols['FM_Test_arenaFaults']) == 0
    finally:
        camera.board.close()
