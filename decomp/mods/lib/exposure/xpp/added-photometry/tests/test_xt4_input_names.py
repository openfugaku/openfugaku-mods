"""The X-T4 2.12 RAW HIGHLIGHT INPUT names (firmware/xt4/2.12: mod-stock-addresses.json, facts.json), read back from the image.

Static checks, no build and no emulator: each setter stores the INPUT byte its name gives, found again on the X-T4
from the X-S10 3.11 port (test_xs10_input_names.py).
"""
from functools import cache
import json
from pathlib import Path
import struct
import unittest

from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[7]
XT4 = 'xt4-212'


@cache
def addresses():
    entry = firmware_registry.load(XT4)
    located = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
    return ({name: hex(entry['address']) for name, entry in located.items()} |
            json.loads(stock_facts.firmware_file(entry, 'mod-stock-addresses.json').read_text())['addresses'])


@cache
def stocks():
    from decomp.tools import mod_port
    return mod_port.load_target(XT4)[1]


def symbol(name):
    return int(addresses()[name], 0)


def word(address):
    for stock in stocks():
        if stock['base'] <= address < stock['base'] + len(stock['data']) - 3:
            return struct.unpack_from('<I', stock['data'], address - stock['base'])[0]
    raise AssertionError(f'{address:#x} is outside every stock unit')


def bl_target(address):
    value = word(address)
    assert value >> 24 == 0xeb, f'{address:#x} holds {value:#010x}, not an unconditional bl'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


def imm16(value):
    return ((value >> 4) & 0xf000) | (value & 0xfff)


def materialized(address):
    low, high = word(address), word(address + 4)
    assert low & 0x0ff00000 == 0x03000000 and high & 0x0ff00000 == 0x03400000, f'{address:#x}'
    return imm16(low) | imm16(high) << 16


class Input(unittest.TestCase):
    FIELDS = (('input_ccd_raw', 0x71, 'input_set_ccd_raw'), ('input_iso', 0x78, 'input_set_iso'),
              ('input_drange', 0x7a, 'input_set_drange'))

    def test_each_setter_stores_its_byte(self):
        block = symbol('input_record_mode')
        self.assertEqual(symbol('input_photometry'), block + 0x5c)
        for name, offset, setter in self.FIELDS:
            with self.subTest(name):
                self.assertEqual(symbol(name), block + offset)
                self.assertEqual(word(symbol(setter)), 0xe92d4830)  # push {r4, r5, fp, lr}
                self.assertEqual(materialized(symbol(setter) + 0x54), block)
                self.assertEqual(word(symbol(setter) + 0x5c), 0xe5c34000 | offset)  # strb r4, [r3, #offset]

    def test_the_drive_byte_and_what_the_dial_gives_it(self):
        """input_cont_mode: its setter 0x01127270, and the routine that turns the DRIVE dial's position into it. CH and
        CL (0x5034, 0x5035) are MODE_CONTINUOUS_ON, 1; 2 is the pre-shot (the setter's log, stringifier 0x0102cd9c)."""
        at, block = 0x01127270, symbol('input_record_mode')
        self.assertEqual(symbol('input_cont_mode'), block + 4)
        self.assertEqual(word(at), 0xe92d4830)
        self.assertEqual(materialized(at + 0x54), block)
        self.assertEqual(word(at + 0x5c), 0xe5c34004)           # strb r4, [r3, #4]
        drives = json.loads((ROOT / 'decomp/mods/targets' / f'{XT4}.json').read_text())['defines']['XPP_STILL_BURST_DRIVES']
        self.assertEqual([int(value, 0) for value in drives], [1, 2])

    def test_reapply_routines_call_the_setters(self):
        def calls(name, size):
            start = symbol(name)
            return {bl_target(at) for at in range(start, start + size, 4) if word(at) >> 24 == 0xeb}
        iso = calls('input_apply_iso', 0xf0)
        for name in ('iso_profile_current_row', 'input_iso_profile_index', 'input_auto_iso_base', 'input_set_iso'):
            self.assertIn(symbol(name), iso, name)
        self.assertIn(symbol('input_set_drange'), calls('input_apply_drange', 0x80))

    def test_auto_iso_base_range_is_stocks_own_list(self):
        getter = symbol('input_auto_iso_base')
        self.assertEqual(word(getter + 0x4c), 0xe30004fe)  # movw r0, #0x4fe
        self.assertEqual(word(getter + 0x5c), 0xe3a0000b)  # mov r0, #0xb: the fallback, MODE_ISO_100
        values = [word(0x014c6aa0 + 16 * i + 8) for i in range(22)]  # property 0x4fe's conversion rows
        self.assertEqual(values, list(range(32, 10, -1)))
        table = 0x014e8518  # DEFAULT SENSITIVITY: keys 0..19, ISO12800..ISO160
        self.assertEqual(word(table + 4), 0x4fe)
        listed, keys = word(table + 0x14), []
        while word(listed + 8 * len(keys)) != 0x7ffffffe:
            keys.append(word(listed + 8 * len(keys)))
        offered = [values[key] for key in keys]
        self.assertEqual(offered, list(range(32, 12, -1)))
        defines = json.loads((ROOT / 'decomp/mods/targets' / f'{XT4}.json').read_text())['defines']
        first, last = int(defines['XPP_RAW_ISO_BASE_FIRST'], 0), int(defines['XPP_RAW_ISO_BASE_LAST'], 0)
        self.assertEqual((first, last), (min(offered), max(offered)))
        self.assertLess(0xb, first)  # the fallback is outside the kept range, so the adapter replaces it
        self.assertIn(int(defines['XPP_RAW_ISO_FALLBACK'], 0), offered)


if __name__ == '__main__':
    unittest.main()
