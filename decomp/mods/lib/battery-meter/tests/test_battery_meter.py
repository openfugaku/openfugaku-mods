"""Execute the compiled battery meter against stock's battery state words.

Fixture addresses (X70 1.10): the raw
ADC5 reading battery_state.measurement at 0xccc15c, the driver report
battery_state.current at 0xccc0fc (selector, reserved, level, status) and
battery_thresholds at 0xccad6c (four 8-byte rows). The stock level getter
executes unchanged.
"""
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from elftools.elf.elffile import ELFFile

MEASUREMENT, REPORT, THRESHOLDS = 0xccc15c, 0xccc0fc, 0xccad6c


class BatteryMeterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/probe')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        m = self.manifest
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5', 'overlay48'), ram_fixture=(),
            payloads=[(int(r['address'], 16), (self.build/r['file']).read_bytes()) for r in m['regions']],
            patches=shared_words.patches(m['words'], ('kernel0', 'section4', 'section5', 'overlay48')),
            fetch_guard=True)
        self.meter = self.h.alloc(512)
        self.reading = self.h.alloc(32)
        self.h.write(THRESHOLDS, b''.join(struct.pack('<HHI', level, 0, 10) for level in (560, 520, 492, 472)))
        self.level(1)
        self.adc(540)

    def level(self, value):
        self.h.write(REPORT, struct.pack('<4i', 0, 0, value, 6))

    def adc(self, value):
        self.h.write(MEASUREMENT, struct.pack('<H', value))

    def call(self, name, *args):
        r = self.h.call(self.symbols[name], args, max_instructions=100000,
                        registers={'cpacr': 0xf << 20, 'fpexc': 1 << 30})  # stock tasks run with VFP on
        self.assertTrue(r['returned'], r)
        self.assertIsNone(r['failure'], r)
        return r['return_value']

    def read(self):
        self.call('x70_battery_meter_read', self.meter, self.reading)
        keys = ('counts', 'sag', 'drain_tenths', 'minutes_left', 'known', 'external')
        return dict(zip(keys, struct.unpack('<6i', self.h.read(self.reading, 24))))

    def run_until(self, start_ms, end_ms, adc_at):
        for ms in range(start_ms, end_ms + 1, 100):
            self.adc(adc_at(ms))
            self.call('x70_battery_meter_update', self.meter, ms)

    def test_idle_reading_sag_and_unknown_rate_before_a_minute(self):
        self.call('x70_battery_meter_start', self.meter, 1000)
        self.assertEqual(self.read(), dict(counts=540, sag=0, drain_tenths=0, minutes_left=-1, known=0, external=0))
        self.run_until(1100, 30000, lambda ms: 532)   # load: the reading sags
        value = self.read()
        self.assertEqual((value['counts'], value['sag'], value['known']), (532, 8, 0))

    def test_falling_reading_gives_rate_and_minutes_to_end(self):
        self.call('x70_battery_meter_start', self.meter, 0)
        # One count every 30 s: 2.0 counts per minute, from 540, over the
        # six-minute window (whole counts make a staircase).
        self.run_until(100, 360000, lambda ms: 540 - ms // 30000)
        value = self.read()
        self.assertTrue(value['known'])
        self.assertTrue(17 <= value['drain_tenths'] <= 22, value)
        # About (528 - 472) / 2 minutes.
        self.assertTrue(24 <= value['minutes_left'] <= 34, value)

    def test_external_power_and_steady_reading(self):
        self.level(7)
        self.adc(700)
        self.call('x70_battery_meter_start', self.meter, 0)
        self.run_until(100, 70000, lambda ms: 700)
        value = self.read()
        self.assertEqual((value['external'], value['known'], value['minutes_left']), (1, 1, -1))
        self.assertEqual(value['drain_tenths'], 0)

    def test_wrapping_clock(self):
        start = 0xffffffff - 30000
        self.call('x70_battery_meter_start', self.meter, start)
        for k in range(1, 3601):
            self.adc(540 - k // 300)
            self.call('x70_battery_meter_update', self.meter, (start + k * 100) & 0xffffffff)
        value = self.read()
        self.assertTrue(value['known'])
        self.assertTrue(17 <= value['drain_tenths'] <= 22, value)


if __name__ == '__main__':
    unittest.main()
