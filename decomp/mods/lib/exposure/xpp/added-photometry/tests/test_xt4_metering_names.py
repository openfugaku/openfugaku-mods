"""The X-T4 2.12 HIGHLIGHT metering names (firmware/xt4/2.12: mod-stock-addresses.json, facts.json), read back from the image.

Static checks, no build and no emulator: the metering, photometry and HIGHLIGHT names of the X-S10 3.11 port, found
again on the X-T4, against the instructions and table words that use them.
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
    """The constant a movw at `address` and the movt of the same register after it build."""
    low = word(address)
    assert low & 0x0ff00000 == 0x03000000, f'{address:#x} is not a movw'
    register = (low >> 12) & 0xf
    for step in range(1, 6):
        high = word(address + 4 * step)
        if high & 0x0ff00000 == 0x03400000 and (high >> 12) & 0xf == register:
            return imm16(low) | imm16(high) << 16
    raise AssertionError(f'no movt follows the movw at {address:#x}')


class CommandTables(unittest.TestCase):
    def test_record_and_live_commands_reach_the_jobs(self):
        rows = {
            0x02609d70: ('metering_capture_command', 'metering_capture_history'),
            0x02609d78: ('metering_process_command', 'metering_process_history'),
            0x02609d20: ('metering_live_capture_command', 'metering_capture_history'),
            0x02609d28: ('metering_live_process_command', 'metering_process_history'),
        }
        for row, (command, job) in rows.items():
            with self.subTest(command=command):
                self.assertEqual(word(row), symbol(command))
                self.assertEqual(bl_target(word(row + 4) + 8), symbol(job))


class Capture(unittest.TestCase):
    def test_call_offsets_match_the_xpro3(self):
        capture = symbol('metering_capture_history')
        calls = {0xc: 'metering_dispatch_storage', 0x28: 'metering_request_copy', 0xf0: 'metering_primary_base',
                 0x1374: 'metering_read_bounded_log_cell', 0x1390: 'metering_read_bounded_log_cell',
                 0x13ac: 'metering_read_bounded_log_cell', 0x13c8: 'metering_read_bounded_log_cell',
                 0x14e0: 'metering_calibration_reference', 0x1b44: 'metering_clamp_log_cell'}
        for offset, name in calls.items():
            with self.subTest(offset=hex(offset)):
                self.assertEqual(bl_target(capture + offset), symbol(name))

    def test_data_the_capture_materializes(self):
        capture = symbol('metering_capture_history')
        self.assertEqual(materialized(capture + 0x14), symbol('metering_request') - 4)
        for offset in (0x88, 0xfc, 0x11d8):
            self.assertEqual(materialized(capture + offset), symbol('metering_ring'))
        for offset in (0xf4, 0xdbc, 0x1358, 0x14ec):
            self.assertEqual(materialized(capture + offset), symbol('metering_primary_samples'))
        self.assertEqual(word(capture + 0x1c), 0xe3a020cc)  # mov r2, #0xcc: the request copy size

    def test_primary_base_returns_the_plane(self):
        base = symbol('metering_primary_base')
        self.assertEqual(materialized(base + 8), 0x3e18eaf0)


class Processor(unittest.TestCase):
    def test_calls(self):
        processor = symbol('metering_process_history')
        self.assertEqual(bl_target(processor + 0x90), symbol('metering_dispatch_storage'))
        self.assertEqual(bl_target(processor + 0xac), symbol('metering_request_copy'))
        self.assertEqual(bl_target(symbol('metering_scene_report_call')), symbol('metering_adjust_scene_report'))

    def test_requests_and_averaged_primary(self):
        processor = symbol('metering_process_history')
        self.assertEqual(materialized(processor + 0x98), symbol('metering_request') - 4)
        self.assertEqual(symbol('metering_working_request'), symbol('metering_request') + 8)
        self.assertEqual(materialized(processor + 0x5f0), symbol('metering_averaged_primary'))

    def test_normalizer(self):
        normalizer = symbol('metering_normalize_brightness')
        self.assertEqual(materialized(normalizer + 0x18), symbol('metering_request') - 4)
        self.assertEqual(bl_target(normalizer + 0x28), symbol('metering_calibration_reference'))


class Tables(unittest.TestCase):
    PHOTOMETRY = 0x3d8  # UI_SETP_PHOTOMETRYMODE
    HIGHLIGHT = 0x456  # UI_SETP_HIGHLIGHT

    def header(self, name):
        address = symbol(name)
        return struct.unpack('<HBBHHIIIIII', b''.join(word(address + 4 * i).to_bytes(4, 'little')
                                                       for i in range(8)))

    def test_headers_rows_and_records(self):
        cases = {
            'photometry_menu_table': (self.PHOTOMETRY, 'photometry_option_rows', 'photometry_option_records'),
            'photometry_menu_alias_table': (self.PHOTOMETRY, 'photometry_option_rows', 'photometry_option_records'),
            'photometry_fn_table': (self.PHOTOMETRY, 'photometry_fn_rows', 'photometry_fn_records'),
            'quickmenu_photometry_table': (self.PHOTOMETRY, 'photometry_q_rows', 'photometry_q_records'),
            'recmenu_highlight_table': (self.HIGHLIGHT, 'recmenu_highlight_rows', 'recmenu_highlight_resources'),
            'quickmenu_highlight_table': (self.HIGHLIGHT, 'quickmenu_highlight_rows',
                                          'quickmenu_highlight_resources'),
        }
        for table, (prop, rows, records) in cases.items():
            with self.subTest(table=table):
                header = self.header(table)
                self.assertEqual(header[3], prop)
                self.assertEqual(header[8], symbol(rows))
                self.assertEqual(header[9], symbol(records))

    def test_photometry_rows_are_the_four_modes(self):
        rows = symbol('photometry_option_rows')
        self.assertEqual([word(rows + 8 * i) for i in range(5)], [0, 1, 2, 3, 0x7ffffffe])


if __name__ == '__main__':
    unittest.main()
