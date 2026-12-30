"""The confirmation worker runs when the camera starts in playback or SET-UP:
it does not wait for REC."""
import json
from pathlib import Path
import struct

import pytest

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
from decomp.mods.lib.tests import modtest
from emulator.testbed.guest_calls import guest_call
from fujimod.emulator.board import Board
from fujimod.emulator.waits import wait_until
from fujimod.remote import Camera, control
from tools import firmware_registry as registry
from tools.raw_exposure.remote import connect_controls, facts


class GuestBoard:
    """Adapt the catalog board to the runtime installer's scanner calls."""
    def __init__(self, board):
        self.board = board
        self.ram = range(1 << 29)
        self.tick_ratio = (24, 1)
        self.testbed_scanner_stub = None

    def __getattr__(self, name):
        return getattr(self.board, name)

    def record(self, *args, **kwargs):
        pass


def stage2_record():
    words = (0x53433242, 1, 44, 1, 0, 0)
    firmware = b'X70-110'.ljust(16, b'\0')
    check = 2166136261
    for value in (*words, *firmware):
        check = ((check ^ value) * 16777619) & 0xffffffff
    return struct.pack('<6I16sI', *words, firmware, check)


STOCK_MODE = 0x00cbd3e0     # frame_policy.field_ce08: 3 REC, 4 playback, 5 SET-UP from REC


def open_playback(press, word):
    press('playback_button')
    return 4


def open_setup(press, word):
    """MENU, then down the menu's tab column to the SET-UP tab."""
    press('menu_ok_button')
    press('selector.left')
    for _ in range(12):
        if word(STOCK_MODE) == 5:
            return 5
        press('selector.down')
    return word(STOCK_MODE)


@pytest.mark.timeout(300)
@pytest.mark.parametrize('open_mode', [open_playback, open_setup], ids=['playback', 'setup'])
def test_confirmation_worker_runs_before_rec(open_mode):
    build = modtest.runtime('sd-boot-v2-runtime')
    entry = registry.load('x70-110')
    with Board.from_inputs(configuration_id=entry['configuration_id'],
            overlays=('x70-110-browser-camera',), update=registry.source_path(entry),
            boot_rom=registry.boot_rom_path(entry),
            camera=ROOT / 'fujimod/catalog/bodies/x70/cameras/reference',
            clock_seconds_2000=845000000,
            # The interactive policy needs the Unicorn engine.
            cpu_backend='unicorn') as board:
        board.set_execution_policy('interactive')
        connect_controls(board, firmware_id='x70-110')
        board.session.set_position('lcd_tilt_switch', 'normal')
        board.native.card_format('sd', json.dumps(dict(sectors=16777216,
            max_dirty_sectors=1 << 20, partition_start=8192,
            sectors_per_cluster=64, label='CAMERA')), {})
        report = board.boot_to_rec()
        assert report['status'] == 'rec' and report['failure'] is None, report
        remote = Camera.from_board(board.native, facts(), quantum=board.quantum,
            window_instructions=100_000, scanout_node='scanout',
            frame_counter_kind='display-timing', frame_counter_pointer='/0/banks/1/frames')
        def word(address, size=4):
            return int.from_bytes(board.read_memory(address, size), 'little')
        def press(name):
            deadline = remote.now + 15 * 12_000_000
            remote.blocking.wait_until_ready(deadline=deadline)
            remote.blocking.press(control(name), deadline=deadline)
            board.run(20_000_000)
        mode = open_mode(press, word)
        wait_until(board, lambda: word(STOCK_MODE) == mode, 'mode opened',
                   instruction_limit=100_000_000)
        assert mode in (4, 5)
        board.write_memory(0x1d01ff00, stage2_record())
        guest = GuestBoard(board)
        # With its inits, as the USB installer runs them: the task service cannot
        # start the worker in an image whose inits never ran.
        symbols = modtest.install_runtime(guest, build, init=True)
        guest_call(guest, symbols['boot'])
        waiting = symbols['waiting_for_start']
        status = symbols['fm_sd_boot_runtime_status']
        # Step 2 (camera started) or later: the worker is past its wait.
        wait_until(board, lambda: word(waiting) == 0 and word(status + 4) >= 2,
                   'confirmation worker running before REC', instruction_limit=100_000_000)
        assert word(STOCK_MODE) == mode
