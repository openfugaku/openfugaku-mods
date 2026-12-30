"""The X-T4 2.12 eye-sensor facts against the firmware image.

Checks the eight symbols declared in firmware/xt4/2.12/mod-stock-addresses.json
and packaged in decomp/mods/stock/xt4-212.generated.json against
stream-00260274: the four BL instructions and their decoded targets, the key
immediates (0x82c and 0x2c), the two register reads (0x13 and 0x18) inside
eye_sensor_poll, the publisher forward, and the 0x11c2/0x11c4 threshold stores.
"""
import json
from pathlib import Path
import struct
import unittest
from tools import firmware_registry, stock_facts

MODS = Path(__file__).resolve().parents[2]
ROOT = MODS.parents[1]
XT4 = 'xt4-212'
APPROACH, DEPARTURE = 0x2c, 0x82c
CALLS = {
    'eye_sensor_departure_call': ('eye_sensor_publish_key', 0xeb00999b),
    'eye_sensor_approach_call': ('eye_sensor_publish_key', 0xeb009987),
    'eye_sensor_event_scan_call': ('eye_sensor_poll', 0xebffff51),
    'eye_sensor_timeout_scan_call': ('eye_sensor_poll', 0xebffff0e),
}
EXPECTED_SYMBOLS = {
    'eye_sensor_poll': 0x011dd370,
    'eye_sensor_departure_call': 0x011dd438,
    'eye_sensor_approach_call': 0x011dd488,
    'eye_sensor_event_scan_call': 0x011dd624,
    'eye_sensor_timeout_scan_call': 0x011dd730,
    'eye_sensor_publish_key': 0x01203aac,
    'eye_sensor_read_register': 0x011dd2f4,
    'eye_sensor_away_threshold': 0x01791748,
}


def bl_target(site, instruction, kinds=(0xeb,)):
    assert instruction >> 24 in kinds, hex(instruction)
    offset = instruction & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return site + 8 + 4 * offset


class Xt4EyeSensorFacts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from decomp.tools import mod_port
        _, stocks, _, _ = mod_port.load_target(XT4)
        cls.stream = next(s for s in stocks if s['name'] == 'stream-00260274')
        cls.declared = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json').read_text())['addresses']
        cls.packaged = json.loads((MODS / 'stock' / f'{XT4}.generated.json').read_text())['targets'][XT4]['symbols']['addresses']

    def word(self, address):
        return struct.unpack_from('<I', self.stream['data'], address - self.stream['base'])[0]

    def test_declared_and_packaged_symbols(self):
        for name, address in EXPECTED_SYMBOLS.items():
            self.assertEqual(int(self.declared[name], 16), address, name)
            self.assertEqual(int(self.packaged[name], 16), address, name)

    def test_calls_reach_their_targets(self):
        for site_name, (target_name, expected) in CALLS.items():
            site = EXPECTED_SYMBOLS[site_name]
            self.assertEqual(self.word(site), expected, site_name)
            self.assertEqual(bl_target(site, expected), EXPECTED_SYMBOLS[target_name], site_name)

    def test_publish_calls_carry_the_eye_keys(self):
        self.assertEqual(
            self.word(EXPECTED_SYMBOLS['eye_sensor_departure_call'] - 4),
            0xe3000000 | ((DEPARTURE >> 12) << 16) | (DEPARTURE & 0xfff),
        )
        self.assertEqual(
            self.word(EXPECTED_SYMBOLS['eye_sensor_approach_call'] - 4),
            0xe3a00000 | APPROACH,
        )

    def test_poll_reads_the_proximity_registers(self):
        reader = EXPECTED_SYMBOLS['eye_sensor_read_register']
        self.assertEqual(self.word(0x011dd3a8), 0xe3a00013)
        self.assertEqual(self.word(0x011dd3c4), 0xe3a00018)
        for site in (0x011dd3ac, 0x011dd3c8):
            self.assertEqual(bl_target(site, self.word(site)), reader)
        self.assertTrue(EXPECTED_SYMBOLS['eye_sensor_poll'] < 0x011dd3ac < 0x011dd3c8 < EXPECTED_SYMBOLS['eye_sensor_departure_call'])

    def test_publisher_forwards_to_the_key_wrapper(self):
        publish = EXPECTED_SYMBOLS['eye_sensor_publish_key']
        self.assertEqual(bl_target(publish + 0x0c, self.word(publish + 0x0c)), 0x012057e4)

    def test_threshold_loads_from_cfgdata_0x11c4_and_0x11c2(self):
        self.assertEqual(self.word(0x011dd548), 0xe30101c4)
        self.assertEqual(self.word(0x011dd550), 0xe301374a)
        self.assertEqual(self.word(0x011dd554), 0xe3403179)
        self.assertEqual(self.word(0x011dd55c), 0xe30101c2)
        self.assertEqual(self.word(0x011dd564), 0xe3013748)
        self.assertEqual(self.word(0x011dd568), 0xe3403179)

    def test_command_0x1400_is_the_event_scan_and_0x1403_the_timed_one(self):
        """The task's queue and command table: the values an X-T4 port gives FM_EYE_SENSOR_QUEUE and FM_EYE_SENSOR_SCAN."""
        self.assertEqual(self.word(0x011dd67c), 0xe3a0503e)  # mov r5, #0x3e: the queue it receives from
        self.assertEqual(self.word(0x011dd69c), 0xe2433b05)  # sub r3, r3, #0x1400
        self.assertEqual(self.word(0x011dd6a4), 0x979ff103)  # ldrls pc, [pc, r3, lsl #2]
        table = [self.word(0x011dd6ac + 4 * index) for index in range(5)]
        self.assertEqual(table, [0x011dd610, 0x011dd62c, 0x011dd6c0, 0x011dd70c, 0x011dd738])
        self.assertTrue(table[0] < EXPECTED_SYMBOLS['eye_sensor_event_scan_call'] < table[1])
        self.assertTrue(table[3] < EXPECTED_SYMBOLS['eye_sensor_timeout_scan_call'] < table[4])
        self.assertEqual(self.word(0x011dc8f0), 0xe3013403)  # the timer callback sends 0x1403
        self.assertEqual(self.word(0x011dc900), 0xe3a0003e)  # to queue 0x3e


if __name__ == '__main__':
    unittest.main()
