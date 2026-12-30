"""Exercise physical SD transitions and real storage on a booted X70."""
import inspect
from pathlib import Path
import struct

import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest


@pytest.mark.timeout(180)
def test_sd_removal_reinsertion_and_read():
    from emulator.browser_factory import make_board
    from emulator.testbed.guest_calls import guest_call
    from tools.continue_rec_scanout import load_profile

    build = modtest.runtime(str(LIB / 'tests/presence_fixture'))
    adapter = lambda **options: options
    parameters = list(inspect.signature(make_board).parameters.values())
    parameters.append(inspect.Parameter('lens_continuation_profile', inspect.Parameter.KEYWORD_ONLY))
    adapter.__signature__ = inspect.Signature(parameters)
    options = load_profile(ROOT / 'tools/bringup/configurations/emulator/x70-110-rec/overlays/x70-110-recorded-rec.json', adapter)
    content = b'cardio after reinsertion'
    options.update(sd_card_profile='declared-blank-sdhc-default-speed-unmeasured',
                   sd_card_present=True, sd_card_sectors=16_777_216,
                   sd_card_format=dict(filesystem='fat32', label='CAMERA', partition_start=8192,
                                       sectors_per_cluster=64, sectors=16_777_216),
                   sd_card_files=(('FUJIMOD/TEST.TXT', content),))
    board = make_board(**options)
    try:
        board.run(65_002_000, pause_after=65_000_000)
        assert board.failure is None
        symbols = modtest.install_runtime(board, build)
        assert guest_call(board, symbols["x70mod_control"], 4) == 0

        def read(name, size=4):
            return board.read_memory(symbols[name] | 0x40000000, size)

        def word(name):
            return struct.unpack('<I', read(name))[0]

        entries = struct.unpack('<3I', read('test_entries', 12))

        def sample():
            guest_call(board, entries[2])
            return struct.unpack('<3I', read('test_snapshot', 12))

        def run_until(predicate, limit=160):
            for _ in range(limit):
                board.run(board.instructions + 1_050_000, pause_after=board.instructions + 1_000_000)
                assert board.failure is None
                if predicate():
                    return
            pytest.fail('timed out waiting for the SD card state')

        initial = sample()
        assert initial[:2] == (1, 1)
        board.native.card_contacts('sd0', False, False)
        run_until(lambda: word('test_count') > 0)
        removed = sample()
        assert removed[:2] == (0, 0)
        assert removed[2] > initial[2]
        board.native.card_contacts('sd0', True, False)
        run_until(lambda: sample()[0] == 1)
        inserted = sample()
        assert inserted[2] > removed[2]
        assert guest_call(board, entries[1]) == 1
        count = word('test_count')
        states = [struct.unpack_from('<3I', read('test_states', min(count, 32) * 12), i * 12)
                  for i in range(min(count, 32))]
        assert any(state[:2] == (0, 0) for state in states)
        assert any(state[0] == 1 and state[2] > removed[2] for state in states)
        assert all(a[2] < b[2] for a, b in zip(states, states[1:]))

        def storage_ready():
            context = word('storage_context_slot')
            return bool(context) and int.from_bytes(
                board.read_memory((context + 0x114) | 0x40000000, 4), 'little') != 0xffffffff

        run_until(storage_ready)
        assert guest_call(board, entries[0]) == 0
        run_until(lambda: word('test_job') in (2, 3))
        assert word('test_job') == 2
        assert read('test_buffer', len(content) + 1) == content + b'\0'
        assert sample()[:2] == (1, 1)
    finally:
        board.close()
