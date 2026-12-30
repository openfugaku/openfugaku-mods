"""Exercise the screen's HDMI output event on a booted X70 through the native sink."""
from pathlib import Path
import struct
import sys

import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
TESTS = Path(__file__).resolve().parents[2] / 'screen/exr2/tests'
from decomp.mods.lib.tests import modtest
from emulator.testbed.guest_calls import guest_call
from emulator.viewer_support import for_firmware
from tools.emulator.prepare.camera_run import make_board, resolve


@pytest.mark.timeout(600)
def test_hdmi_hotplug_events():
    build = modtest.runtime(str(TESTS / 'hdmi-events'))
    profile = resolve('x70-110', scenario='connected-hdmi')
    board = make_board(profile, clock_seconds_2000=0)
    try:
        board.run(100_000_000, pause_after=100_000_000)
        assert not board.failure, board.failure
        session = for_firmware('x70-110').interactive_session(
            board, options=profile.factory_options, frame_format='rgb')
        session.use_analytic_scene()
        assert session.sample(pixels=False)['ui']['mode'] == 3
        symbols = modtest.install_runtime(board, build)

        def word(name):
            return int.from_bytes(board.read_memory(symbols[name], 4, cpu_id=0), 'little')

        def observed():
            return struct.unpack('<II', board.read_memory(symbols['FM_Test_hdmiObserved'], 8, cpu_id=0))

        def query():
            guest_call(board, symbols['FM_Test_readHdmi'])
            return observed()

        def advance_until(predicate, description):
            for _ in range(100):
                session._advance(2_000_000)
                assert not board.failure, board.failure
                assert not session.execution_error, session.execution_error
                if predicate():
                    return
            pytest.fail(f'{description} did not complete')

        assert word('FM_Test_hdmiCalls') == 0
        assert query() == (0, 0)
        controls = next(device for device in board.devices if callable(getattr(device, 'set_gpio_input_pin', None)))
        board.set_hdmi_connected(True, source='HDMI event test: cable inserted')
        controls.set_gpio_input_pin(0, 1, 0, source='HDMI event test: cable contact inserted')
        advance_until(lambda: word('FM_Test_hdmiCalls') >= 1, 'HDMI activation')
        assert word('FM_Test_hdmiCalls') == 1
        assert observed() == (1, 1)
        assert query() == (1, 1)
        stock = modtest.mod.build.read_symbols('app')
        guest_call(board, stock['hdmi_enter_active_state'])
        assert word('FM_Test_hdmiCalls') == 1
        assert query() == (1, 1)
        board.set_hdmi_connected(False, source='HDMI event test: cable removed')
        controls.set_gpio_input_pin(0, 1, 1, source='HDMI event test: cable contact removed')
        advance_until(lambda: word('FM_Test_hdmiCalls') >= 2, 'HDMI reset')
        assert word('FM_Test_hdmiCalls') == 2
        assert observed() == (0, 2)
        assert query() == (0, 2)
        guest_call(board, stock['hdmi_reset_link'])
        assert word('FM_Test_hdmiCalls') == 2
        assert query() == (0, 2)
        assert not board.state()['bus']['unmodeled']
    finally:
        board.close()
