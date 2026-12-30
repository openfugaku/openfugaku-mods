"""The X-S10 3.11 RAW HIGHLIGHT INPUT names (decomp/mods/targets/xs10-311.json), read back from the image.

Static checks, no build and no emulator: the INPUT bytes, their setters, the native ISO and DR reapply routines and
the Auto ISO base getter are the X-T20 2.11 bindings (RAW-INPUT.md), found again on the
X-S10 by their $INPUT log strings and call sites.
"""
from functools import cache
import json
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[7]
XS10 = 'xs10-311'
INPUT = 0x01b880a0


@cache
def target():
    return json.loads((ROOT / 'decomp/mods/targets' / f'{XS10}.json').read_text())


@cache
def stocks():
    from decomp.tools import mod_port
    return mod_port.load_target(XS10)[1]


def symbol(name):
    return int(target()['symbols'][name], 0)


def word(address):
    for stock in stocks():
        if stock['base'] <= address < stock['base'] + len(stock['data']) - 3:
            return struct.unpack_from('<I', stock['data'], address - stock['base'])[0]
    raise AssertionError(f'{address:#x} is outside every stock unit')


def text(address):
    out = b''
    while not out.endswith(b'\0'):
        out += struct.pack('<I', word(address + len(out)))[:1]
    return out[:-1].decode(errors='replace')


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
    # name, INPUT offset, setter, its strb, the movw of its log string, the string
    FIELDS = (
        ('input_record_mode', 0x00, 0x011528b4, 0x01152910, 0x01152930, '$INPUT eRecordMode '),
        ('input_cont_mode', 0x04, 0x01152b98, 0x01152bf4, 0x01152c14, '$INPUT eContMode '),
        ('input_photometry', 0x5c, 0x011532d8, 0x01153334, 0x01153354, '$INPUT ePhotometry '),
        ('input_ccd_raw', 0x71, 0x01153fd4, 0x01154030, 0x01154050, '$INPUT eCcdRaw '),
        ('input_iso', 0x78, 0x01154a04, 0x01154a60, 0x01154a80, '$INPUT eISO '),
        ('input_drange', 0x7a, 0x01157dc4, 0x01157e20, 0x01157e40, '$INPUT eModeDRange '),
    )

    def test_each_byte_is_the_one_its_setter_stores(self):
        for name, offset, setter, store, log, label in self.FIELDS:
            with self.subTest(name):
                self.assertEqual(symbol(name), INPUT + offset)
                self.assertEqual(word(setter), 0xe92d4830)  # push {r4, r5, fp, lr}
                self.assertEqual(materialized(store - 8), INPUT)
                self.assertEqual(word(store), 0xe5c34000 | offset)  # strb r4, [r3, #offset]
                self.assertIn(label, text(materialized(log)))

    def test_burst_drives_are_the_continuous_modes(self):
        """The still chain's burst values are the ones stock's eContMode stringifier names CONTINUOUS ON and PRE."""
        names = 0x0102cb6c
        self.assertEqual(word(names + 0x18), 0xe3500001)  # cmp r0, #1; beq names + 0x90
        self.assertEqual(text(materialized(names + 0x90)), 'MODE_CONTINUOUS_ON')
        self.assertEqual(word(names + 0x20), 0xe3500002)  # cmp r0, #2; beq names + 0xa4
        self.assertEqual(text(materialized(names + 0xa4)), 'MODE_CONTINUOUS_PRE')
        self.assertEqual([int(value, 0) for value in target()['defines']['XPP_STILL_BURST_DRIVES']], [1, 2])

    def test_setters(self):
        self.assertEqual(symbol('input_set_ccd_raw'), 0x01153fd4)
        self.assertEqual(symbol('input_set_iso'), 0x01154a04)
        self.assertEqual(symbol('input_set_drange'), 0x01157dc4)

    def test_reapply_routines_call_the_setters(self):
        self.assertEqual(word(symbol('input_apply_iso')), 0xe92d48f0)  # push {r4-r7, fp, lr}
        self.assertEqual(bl_target(0x01180f8c), symbol('iso_profile_current_row'))
        self.assertEqual(bl_target(0x01180f90), symbol('input_iso_profile_index'))
        self.assertEqual(bl_target(0x01180fa0), symbol('input_auto_iso_base'))
        self.assertEqual(bl_target(0x01181004), symbol('input_set_iso'))
        self.assertEqual(word(symbol('input_apply_drange')), 0xe92d4830)
        self.assertEqual(word(0x01180280), 0xe300145e)  # movw r1, #0x45e (UI_SETP_DRANGE)
        self.assertEqual(bl_target(0x011802b0), symbol('input_set_drange'))

    def test_auto_iso_base_values(self):
        """Property 0x519's conversion rows: eISO 32..11 (ISO12800..ISO100), the range the adapter keeps."""
        getter = symbol('input_auto_iso_base')
        self.assertEqual(word(getter + 0x44), 0xe3000519)  # movw r0, #0x519
        self.assertEqual(word(getter + 0x54), 0xe3a0000b)  # mov r0, #0xb: the fallback, MODE_ISO_100
        rows = word(0x01788e80 + 0x519 * 4)
        values = [word(rows + 16 * i + 8) for i in range(22)]
        self.assertEqual(values, list(range(32, 10, -1)))
        self.assertEqual(word(rows + 16 * 22 + 8), 0xffff)
        # The bases stock offers are the rows of its own DEFAULT SENSITIVITY list (UI_SETP_ISOAUTO_SET_BASE
        # table 0x0150b4a8): keys 0..19, ISO12800..ISO160. The conversion table has two more rows (ISO125,
        # ISO100) that no list offers, and the getter's missing-profile fallback is one of them.
        listed = word(0x0150b4a8 + 0x14)
        keys = []
        while word(listed + 8 * len(keys)) != 0x7ffffffe:
            keys.append(word(listed + 8 * len(keys)))
        offered = [values[key] for key in keys]
        self.assertEqual(offered, list(range(32, 12, -1)))
        defines = target()['defines']
        first, last = int(defines['XPP_RAW_ISO_BASE_FIRST'], 0), int(defines['XPP_RAW_ISO_BASE_LAST'], 0)
        self.assertEqual((first, last), (min(offered), max(offered)))
        self.assertLess(0xb, first)  # the fallback is outside the kept range, so the adapter replaces it
        self.assertIn(int(defines['XPP_RAW_ISO_FALLBACK'], 0), offered)


if __name__ == '__main__':
    unittest.main()
