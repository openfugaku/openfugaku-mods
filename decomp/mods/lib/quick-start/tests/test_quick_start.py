"""QUICK START decision, run as linked ARM code over stock bytes.

quick_start_delay wraps the four calls of ui_calculate_mode_dependent_delay_value
(0x008fa6bc), the sleep window stock reads when POWER turns off. Stock's
profile reads are stubbed with chosen values; the stock window function, the
decider ui_update_event_state (0x008fa87c) and its exclusions run as stock code.
"""
from elftools.elf.elffile import ELFFile
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

STOCK_DELAY = 0x008fa6bc         # ui_calculate_mode_dependent_delay_value
CALL_SITES = (0x008faadc, 0x0103b6c8, 0x010537b4, 0x01066ed0)   # its four callers' BLs
EVENT_STATE = 0x008fa87c         # ui_update_event_state
POWER_OFF_EVENT = 0x11
SLEEP, POWOFF = 0xd, 0xe
# frame_policy offsets
SM_STATE, D0C0, D198, F11BA0 = 0xce14, 0xd0c0, 0xd198, 0x11ba0
# cfgdata bytes mirrored in overlay_debug_state: sleep windows x 5.6 s
WINDOWS = {0xf2: 0, 0xf3: 255, 0xf4: 0, 0xf5: 107, 0xf6: 0}
TEN, TWENTY_THREE, CAP = 600, 1428, 1428


class QuickStartTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(str(LIB / 'tests/probe'))
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {symbol.name: symbol['st_value'] for symbol in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        cls.stock = modtest.mod.build.read_symbols('app')

    def setUp(self):
        self.fixture = NativeFixture(self.build, max_instructions=200_000)
        self.profile = {}            # setting -> current value (and mapped value)
        self.bits = set()            # frame ce38 bits that test as set
        h = self.fixture.h
        h.stub(self.stock['ui_setting_get_current_profile_value_forward'],
               lambda c: self.profile.get(c.arg(0), 0), label='chosen profile values')
        # Tests choose mapped values directly: the mapping returns its input.
        h.stub(self.stock['uicom_map_setting_code'], lambda c: c.arg(1),
               label='profile value is the mapped value')
        h.stub(self.stock['ui_frame_test_bit_ce38'], lambda c: int(c.arg(0) in self.bits),
               label='chosen ce38 bits')
        h.stub(self.stock['ui_setting_mode_flag_is_set'], 0, label='no mode flags')
        self.frame = self.stock['frame_policy']
        windows = self.stock['overlay_debug_state']
        for offset, value in WINDOWS.items():
            h.write(windows + offset, bytes([value]))
        self.windows = windows

    def quick_start(self, seconds):
        self.fixture.call(self.symbols['probe_quick_start'], (seconds,))

    def high_performance(self, on, ovf_eco=0):
        # 0xe5 UI_SETP_RESTART mapped nonzero when HIGH PERFORMANCE is on;
        # 0x59 UI_SETP_OVF_ECO selects the longer stock window.
        self.profile[0xe5] = 1 if on else 0
        self.profile[0x59] = ovf_eco

    def delay(self):
        value = self.fixture.call(self.symbols['quick_start_delay'])
        return value - (1 << 32) if value >> 31 else value

    def decide(self):
        self.fixture.put(self.frame + SM_STATE, 0)
        self.fixture.call(EVENT_STATE, (POWER_OFF_EVENT,))
        return self.fixture.get(self.frame + SM_STATE)

    def test_every_stock_caller_is_wrapped(self):
        words = {int(w['address'], 16): int(w['new'], 16) for w in modtest.load_manifest(self.build)['words']}
        target = self.symbols['quick_start_delay']
        for site in CALL_SITES:
            word = words.get(site)
            self.assertIsNotNone(word, hex(site))
            offset = ((word & 0xffffff) ^ 0x800000) - 0x800000
            self.assertEqual(word >> 24, 0xeb, hex(site))           # BL, always
            self.assertEqual(site + 8 + offset * 4, target, hex(site))
        self.assertNotIn(STOCK_DELAY, words)                        # stock body intact

    # OFF passes stock through
    def test_off_without_high_performance_powers_off(self):
        self.quick_start(0)
        self.high_performance(False)
        self.assertEqual(self.delay(), 0)
        self.assertEqual(self.decide(), POWOFF)

    def test_off_keeps_stock_high_performance_windows(self):
        self.quick_start(0)
        self.high_performance(True, ovf_eco=0)
        self.assertEqual(self.delay(), 599)          # 107 x 5.6, truncated as stock
        self.high_performance(True, ovf_eco=1)
        self.assertEqual(self.delay(), 1428)         # 255 x 5.6
        self.assertEqual(self.decide(), SLEEP)

    def test_off_keeps_the_stock_ten_second_case(self):
        self.quick_start(0)
        self.high_performance(False)
        self.fixture.put(self.frame + D0C0, 1)
        self.assertEqual(self.delay(), 10)

    def test_off_reads_other_stock_windows(self):
        self.quick_start(0)
        self.high_performance(False, ovf_eco=1)
        self.fixture.h.write(self.windows + 0xf6, bytes([45]))   # 45 x 5.6 = 251.99...
        self.assertEqual(self.delay(), 251)
        self.fixture.put(self.frame + D198, 1)
        self.fixture.h.write(self.windows + 0xf2, bytes([180]))
        self.assertEqual(self.delay(), 1007)
        self.fixture.put(self.frame + D198, 2)                  # neither: stock gives 0
        self.assertEqual(self.delay(), 0)
        self.high_performance(False, ovf_eco=0)
        self.fixture.h.write(self.windows + 0xf4, bytes([85]))  # 85 x 5.6 = 475.99...
        self.assertEqual(self.delay(), 475)

    # The window
    def test_ten_minutes(self):
        self.quick_start(TEN)
        self.high_performance(False)
        self.assertEqual(self.delay(), TEN)
        self.assertEqual(self.decide(), SLEEP)

    def test_twenty_three_minutes(self):
        self.quick_start(TWENTY_THREE)
        self.high_performance(False)
        self.assertEqual(self.delay(), TWENTY_THREE)
        self.assertEqual(self.decide(), SLEEP)

    def test_quick_start_wins_over_high_performance(self):
        self.quick_start(TEN)
        self.high_performance(True, ovf_eco=1)       # stock alone: 1428
        self.assertEqual(self.delay(), TEN)

    def test_cap_is_one_hardware_sleep(self):
        for seconds in (1429, 1431, 3600, 0x7fffffff):
            self.quick_start(seconds)
            self.assertEqual(self.delay(), CAP, seconds)

    # Exclusions still win
    def test_interval_shooting_keeps_the_stock_value(self):
        self.quick_start(TEN)
        self.profile[0x182] = 1
        self.assertEqual(self.delay(), 0)            # cfgdata 0xf6 = 0
        self.fixture.h.write(self.windows + 0xf6, bytes([50]))
        self.assertEqual(self.delay(), 280)

    def test_decider_exclusions_power_off(self):
        self.quick_start(TEN)
        self.high_performance(False)
        self.assertEqual(self.decide(), SLEEP)
        for bit in (0x17, 0x18, 0x1b):
            self.bits = {bit}
            self.assertEqual(self.decide(), POWOFF, hex(bit))
        self.bits = set()
        for state in (2, 3):
            self.fixture.put(self.frame + F11BA0, state)
            self.assertEqual(self.decide(), POWOFF, state)
        self.fixture.put(self.frame + F11BA0, 0)
        self.profile[0xae] = 2                       # USB mode
        self.assertEqual(self.decide(), POWOFF)


if __name__ == '__main__':
    unittest.main()
