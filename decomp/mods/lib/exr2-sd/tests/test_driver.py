#!/usr/bin/env python3
"""DriverHarness checks of the polled EXR II SD0 driver and FatFs adapter.

The fixture mod links this library and FatFs into the X70 runtime payload.
Its entry points run in FirmwareHarness against the native SDHC card model;
every call is bounded, has no interrupt asserted and leaves no scheduled
completion pending. Run directly, or through the mod test tool:

    .venv/bin/python decomp/mods/lib/exr2-sd/tests/test_driver.py
"""
from pathlib import Path
import hashlib
import json
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest  # noqa: E402

SECTORS = 0x800000
HOST_BASE = 0xfff50000
INITIALIZATION_CLOCK = 0x440
TRANSFER_CLOCK = 0x500
POLL_LIMIT = 100000
RCA = 0x1234
SCRATCH_BASE = 0x2800000
STATE_BUFFER = SCRATCH_BASE
PARENT_BUFFER = STATE_BUFFER + 0x100
DATA_BUFFER = SCRATCH_BASE + 0x1000
PATH_BUFFER = SCRATCH_BASE + 0xf000
LOG_BUFFER = SCRATCH_BASE + 0xe000
# Starts 0x31000 into a 512 KiB SDMA boundary, so a read's first part is short.
LARGE_BUFFER = SCRATCH_BASE + 0x31000
LARGE_READ_SECTORS = 3000
SCRATCH_SIZE = LARGE_BUFFER - SCRATCH_BASE + LARGE_READ_SECTORS * 512
MAX_INSTRUCTIONS = 20_000_000


def signed(value):
    return struct.unpack('<i', struct.pack('<I', value))[0]


class DriverTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/fixture')
        cls.manifest = modtest.load_manifest(cls.build)
        cls.payloads = []
        for region in cls.manifest['regions']:
            data = (cls.build / region['file']).read_bytes()
            if len(data) != region['size'] or hashlib.sha256(data).hexdigest() != region['sha256']:
                raise AssertionError('fixture region differs from its manifest')
            cls.payloads.append((int(region['address'], 16), data))
        cls.symbols = {symbol['name']: int(symbol['address'], 16)
                       for symbol in cls.manifest['symbols']}
        libraries = {entry['name'] for entry in cls.manifest.get('libs', [])}
        if not {'sd-host', 'sd-host/exr2', 'sd-fat-device', 'fatfs'} <= libraries:
            raise AssertionError('fixture did not link the expected libraries')

    def make_harness(self, present=True, initialization_fault='none', high_speed=False):
        from tools.emulator.prepare.exr2 import NativeNode
        from tools.emulator.prepare.harness import FirmwareHarness
        from tools.firmware_registry import registered_emulator_profile

        profile = registered_emulator_profile('x70-110')
        card = NativeNode(
            'sd0',
            dict(kind='sd-host', options=dict(
                base=HOST_BASE, protocol='sdhc', transfer_ticks=1,
                clock_ticks=2, rca=RCA, ram_bytes=profile.ram_size,
                initialization_fault=initialization_fault, high_speed=high_speed),
                card=dict(kind='blank', options=dict(
                    sectors=SECTORS, max_dirty_sectors=1 << 16)),
                present=present, protected=False,
                irq={'Core': {'core': 0, 'line': 78}}),
            ((HOST_BASE, HOST_BASE + 0x40),
             (HOST_BASE + 0x100, HOST_BASE + 0x108)))
        harness = FirmwareHarness(
            firmware='x70-110', sections=('section5',),
            ram_fixture=((SCRATCH_BASE, bytes(SCRATCH_SIZE)),),
            payloads=self.payloads, fetch_guard=True,
            transaction_limit=1 << 20, devices=(card,))
        return harness

    def call_result(self, harness, name, args=()):
        result = harness.call(
            self.symbols[name], args, max_instructions=MAX_INSTRUCTIONS,
            allowed_code=[(base, base + len(data)) for base, data in self.payloads])
        self.assertTrue(result['returned'], result['failure'])
        self.assertIsNone(result['failure'])
        self.assertEqual([event for event in result['irq_events']
                          if event['high']], [])
        self.assertEqual(result['pending_scheduled_completions'], 0)
        return signed(result['return_value']), result

    def call(self, harness, name, args=()):
        return self.call_result(harness, name, args)[0]

    def configure(self, harness):
        self.assertEqual(self.call(harness, 'fixture_configure', (
            HOST_BASE, INITIALIZATION_CLOCK, TRANSFER_CLOCK, POLL_LIMIT)), 0)

    def format_card(self, harness, files=()):
        from tools.emulator.prepare.card import CardFiles
        card = CardFiles.for_board(harness.board)
        card.format(dict(label='EXR2SD', partition_start=8192,
                         sectors_per_cluster=8, sectors=SECTORS,
                         max_dirty_sectors=1 << 16), files)
        return card

    def card_state(self, harness):
        self.call(harness, 'fixture_card_state', (STATE_BUFFER,))
        return struct.unpack('<4I', harness.read(STATE_BUFFER, 16))

    def host_state(self, harness):
        self.call(harness, 'fixture_host_state', (STATE_BUFFER,))
        return struct.unpack('<6I', harness.read(STATE_BUFFER, 24))

    def test_initializes_sdhc_card_and_leaves_reinitializable_state(self):
        harness = self.make_harness()
        self.configure(harness)
        card = self.format_card(harness)
        self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
        flags, rca, sectors, _delays = self.card_state(harness)
        self.assertEqual(flags, 3)  # initialized and high capacity.
        self.assertEqual(rca, RCA)
        self.assertEqual(sectors, SECTORS)
        self.assertEqual(card.medium().sectors, SECTORS)

        present, host_control, clock_control, normal, error, block_size = \
            self.host_state(harness)
        self.assertNotEqual(present & (1 << 16), 0)
        self.assertNotEqual(host_control & 0x100, 0)  # Power on.
        self.assertNotEqual(host_control & 0x2, 0)    # Four-bit bus.
        self.assertEqual(host_control & 0x18, 0)      # SDMA, not ADMA.
        self.assertEqual(clock_control & 7, 7)
        self.assertEqual((normal, error), (0, 0))
        self.assertEqual(block_size, 512)

        pattern = bytes((index * 5 + 1) & 0xff for index in range(512))
        harness.write(DATA_BUFFER, pattern)
        self.assertEqual(self.call(harness, 'fixture_write_sector',
                                   (400, DATA_BUFFER)), 0)
        self.assertEqual(card.medium().sector(400), pattern)

        self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
        self.assertEqual(self.card_state(harness)[0], 3)
        self.assertEqual(self.call(harness, 'fixture_read_sector',
                                   (400, DATA_BUFFER)), 0)
        self.assertEqual(harness.read(DATA_BUFFER, 512), pattern)
        self.assertEqual(self.host_state(harness)[3:5], (0, 0))

    def test_single_and_multiple_block_reads_and_writes(self):
        harness = self.make_harness()
        self.configure(harness)
        card = self.format_card(harness)
        self.assertEqual(self.call(harness, 'fixture_initialize'), 0)

        value, result = self.call_result(harness, 'fixture_read_sector',
                                         (0, DATA_BUFFER))
        self.assertEqual(value, 0)
        commands = [item['value'] for item in result['transactions']
                    if item['operation'] == 'write' and
                    item['address'] == HOST_BASE + 0x0c and
                    item['size'] == 4]
        self.assertIn(0x113a0010, commands)
        self.assertEqual(harness.read(DATA_BUFFER, 512),
                         card.medium().sector(0))
        value, result = self.call_result(harness, 'fixture_read',
                                         (0, 8, DATA_BUFFER))
        self.assertEqual(value, 0)
        commands = [item['value'] for item in result['transactions']
                    if item['operation'] == 'write' and
                    item['address'] == HOST_BASE + 0x0c and
                    item['size'] == 4]
        self.assertIn(0x123a0037, commands)
        self.assertIn(8, [item['value'] for item in result['transactions']
                          if item['operation'] == 'write' and
                          item['address'] == HOST_BASE + 0x06])
        self.assertEqual(harness.read(DATA_BUFFER, 8 * 512),
                         b''.join(card.medium().sector(lba)
                                  for lba in range(8)))

        multi = bytes((index * 13 + 5) & 0xff for index in range(8 * 512))
        harness.write(DATA_BUFFER, multi)
        value, result = self.call_result(harness, 'fixture_write',
                                         (100, 8, DATA_BUFFER))
        self.assertEqual(value, 0)
        commands = [item['value'] for item in result['transactions']
                    if item['operation'] == 'write' and
                    item['address'] == HOST_BASE + 0x0c and
                    item['size'] == 4]
        self.assertIn(0x193a0027, commands)
        for index in range(8):
            self.assertEqual(card.medium().sector(100 + index),
                             multi[index * 512:(index + 1) * 512])

        single = bytes((index * 3 + 7) & 0xff for index in range(512))
        harness.write(DATA_BUFFER, single)
        value, result = self.call_result(harness, 'fixture_write_sector',
                                         (300, DATA_BUFFER))
        self.assertEqual(value, 0)
        self.assertIn(1, [item['value'] for item in result['transactions']
                          if item['operation'] == 'write' and
                          item['address'] == HOST_BASE + 0x06])
        self.assertEqual(card.medium().sector(300), single)

        unaligned = bytes((index * 11 + 9) & 0xff for index in range(1024))
        harness.write(DATA_BUFFER + 3, unaligned)
        self.assertEqual(self.call(harness, 'fixture_write',
                                   (200, 2, DATA_BUFFER + 3)), 0)
        self.assertEqual(card.medium().sector(200), unaligned[:512])
        self.assertEqual(card.medium().sector(201), unaligned[512:])
        self.assertEqual(self.call(harness, 'fixture_read',
                                   (200, 2, DATA_BUFFER + 7)), 0)
        self.assertEqual(harness.read(DATA_BUFFER + 7, 1024), unaligned)

        harness.write(DATA_BUFFER, multi)
        self.assertEqual(self.call(harness, 'fixture_write',
                                   (600, 8, DATA_BUFFER)), 0)
        alias = DATA_BUFFER | 0x40000000
        self.assertEqual(self.call(harness, 'fixture_read',
                                   (600, 8, alias)), 0)
        self.assertEqual(harness.read(DATA_BUFFER, 8 * 512), multi)

    def test_fatfs_mounts_and_reads_and_writes_files(self):
        hello = bytes((index * 7 + 1) & 0xff for index in range(5000))
        new_file = bytes((index * 11 + 3) & 0xff for index in range(7000))
        harness = self.make_harness()
        self.configure(harness)
        card = self.format_card(harness, [('HELLO.TXT', hello)])
        self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
        self.assertEqual(self.call(harness, 'fixture_fat_mount'), 0)

        harness.write(PATH_BUFFER, b'HELLO.TXT\0')
        self.assertEqual(self.call(harness, 'fixture_fat_read',
                                   (PATH_BUFFER, DATA_BUFFER, 6000)),
                         len(hello))
        self.assertEqual(harness.read(DATA_BUFFER, len(hello)), hello)

        harness.write(DATA_BUFFER, new_file)
        harness.write(PATH_BUFFER, b'NEW.BIN\0')
        self.assertEqual(self.call(harness, 'fixture_fat_write',
                                   (PATH_BUFFER, DATA_BUFFER, len(new_file))),
                         0)
        self.assertEqual(card.read('/NEW.BIN'), new_file)
        self.assertEqual(self.call(harness, 'fixture_fat_unmount'), 0)

        self.assertEqual(self.call(harness, 'fixture_fat_mount'), 0)
        self.assertEqual(self.call(harness, 'fixture_fat_read',
                                   (PATH_BUFFER, DATA_BUFFER, 8000)),
                         len(new_file))
        self.assertEqual(harness.read(DATA_BUFFER, len(new_file)), new_file)
        self.assertEqual(self.call(harness, 'fixture_fat_unmount'), 0)

    def commands(self, result):
        return [item['value'] for item in result['transactions']
                if item['operation'] == 'write' and
                item['address'] == HOST_BASE + 0x0c and item['size'] == 4]

    def test_adopts_an_identified_card_without_power_up(self):
        harness = self.make_harness()
        try:
            self.configure(harness)
            card = self.format_card(harness)
            self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
            value, result = self.call_result(harness, 'fixture_adopt')
            self.assertEqual(value, 0)
            self.assertEqual(self.commands(result),
                             [0x07000000, 0x031a0000, 0x09090000, 0x071b0000,
                              0x101a0000, 0x371a0000, 0x061a0000, 0x0d1a0000])
            self.assertNotIn(HOST_BASE + 0x2e, [
                item['address'] for item in result['transactions']
                if item['operation'] == 'write' and item['size'] == 2
                and item['value'] & 0x100])
            self.assertEqual(self.card_state(harness)[:3], (3, RCA, SECTORS))
            self.assertEqual(self.host_state(harness)[1] & 0x106, 0x102)
            self.assertEqual(self.call(harness, 'fixture_read', (0, 8, DATA_BUFFER)), 0)
            self.assertEqual(harness.read(DATA_BUFFER, 4096),
                             b''.join(card.medium().sector(lba) for lba in range(8)))
        finally:
            harness.board.close()

    def test_adoption_refuses_a_host_that_never_powered_the_card(self):
        harness = self.make_harness()
        try:
            self.configure(harness)
            self.format_card(harness)
            self.assertEqual(self.call(harness, 'fixture_adopt'), -9)
            self.assertEqual(self.card_state(harness)[0] & 1, 0)
        finally:
            harness.board.close()

    def test_each_part_is_reported_while_the_next_transfers(self):
        harness = self.make_harness()
        try:
            self.configure(harness)
            card = self.format_card(harness)
            self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
            sectors = LARGE_READ_SECTORS
            value, result = self.call_result(
                harness, 'fixture_read_observed', (0, sectors, LARGE_BUFFER, LOG_BUFFER))
            self.assertEqual(value, 0)
            self.assertEqual(self.commands(result).count(0x123a0037), 4)
            count = struct.unpack('<I', harness.read(LOG_BUFFER, 4))[0]
            parts = [struct.unpack_from('<3I', harness.read(LOG_BUFFER + 4 + 12 * n, 12))
                     for n in range(count)]
            first = (0x80000 - (LARGE_BUFFER & 0x7ffff)) // 512
            lengths = [first, 1024, 1024, sectors - first - 2048]
            self.assertEqual([(address, length) for address, length, _ in parts],
                             [(LARGE_BUFFER + 512 * sum(lengths[:n]), 512 * lengths[n])
                              for n in range(4)])
            # Each report (its present-state read) follows the next part's
            # CMD18, so the report's work overlaps that transfer.
            order = [('command' if item['address'] == HOST_BASE + 0x0c else 'report')
                     for item in result['transactions']
                     if (item['operation'] == 'write' and item['size'] == 4 and
                         item['address'] == HOST_BASE + 0x0c and
                         item['value'] == 0x123a0037) or
                     (item['operation'] == 'read' and item['address'] == HOST_BASE + 0x24)]
            self.assertEqual(order, ['command', 'command', 'report', 'command', 'report',
                                     'command', 'report', 'report'])
            self.assertEqual(harness.read(LARGE_BUFFER, 512 * sectors),
                             b''.join(card.medium().sector(lba) for lba in range(sectors)))
        finally:
            harness.board.close()

    def test_fatfs_reads_a_contiguous_file_in_one_request(self):
        data = bytes((index * 17 + 3) & 0xff for index in range(100_000))
        harness = self.make_harness()
        try:
            self.configure(harness)
            self.format_card(harness, [('BIG.BIN', data)])
            self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
            self.assertEqual(self.call(harness, 'fixture_fat_mount'), 0)
            harness.write(PATH_BUFFER, b'BIG.BIN\0')
            value, result = self.call_result(harness, 'fixture_fat_read',
                                             (PATH_BUFFER, LARGE_BUFFER, len(data)))
            self.assertEqual(value, len(data))
            self.assertEqual(harness.read(LARGE_BUFFER, len(data)), data)
            counts = [item['value'] for item in result['transactions']
                      if item['operation'] == 'write' and
                      item['address'] == HOST_BASE + 0x06 and item['value'] > 1]
            self.assertEqual(counts, [len(data) // 512])
        finally:
            harness.board.close()

    def test_high_speed_cmd6_and_resumed_host(self):
        harness = self.make_harness(high_speed=True)
        try:
            self.configure(harness)
            sd_card = self.format_card(harness)
            self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
            for resumed in (False, True):
                if resumed:
                    self.assertEqual(self.call(harness, 'fixture_resume'), 0)
                value, result = self.call_result(harness, 'fixture_high_speed', (PARENT_BUFFER,))
                self.assertEqual(value, 0)
                writes = [t for t in result['transactions'] if t['operation'] == 'write']
                self.assertEqual([t['value'] for t in writes if t['address'] == HOST_BASE + 12],
                                 [0x063a0011, 0x063a0011, 0x0d1a0000])
                self.assertEqual([t['value'] for t in writes if t['address'] == HOST_BASE + 8],
                                 [1, 0x80fffff1, RCA << 16])
                self.assertEqual(self.host_state(harness)[1] & 6, 6)
                self.assertEqual(self.host_state(harness)[2], 7)
                self.assertEqual(self.host_state(harness)[5], 512)
                self.assertEqual(harness.read(PARENT_BUFFER, 4), b'\1\0\0\0')
                self.assertEqual(self.call(harness, 'fixture_read', (0, 8, DATA_BUFFER)), 0)
                self.assertEqual(harness.read(DATA_BUFFER, 4096),
                                 b''.join(sd_card.medium().sector(lba) for lba in range(8)))
            self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
            self.assertEqual(self.host_state(harness)[1] & 4, 0)
            self.assertEqual(self.host_state(harness)[2], TRANSFER_CLOCK | 7)
        finally:
            harness.board.close()

    def test_unsupported_high_speed_stays_slow_and_reads(self):
        harness = self.make_harness()
        try:
            self.configure(harness)
            sd_card = self.format_card(harness)
            self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
            self.assertEqual(self.call(harness, 'fixture_high_speed', (PARENT_BUFFER,)), -8)
            self.assertEqual(self.host_state(harness)[1] & 4, 0)
            self.assertEqual(self.host_state(harness)[2], TRANSFER_CLOCK | 7)
            self.assertEqual(self.host_state(harness)[5], 512)
            self.assertEqual(harness.read(PARENT_BUFFER, 4), bytes(4))
            self.assertEqual(self.call(harness, 'fixture_read_sector', (0, DATA_BUFFER)), 0)
            self.assertEqual(harness.read(DATA_BUFFER, 512), sd_card.medium().sector(0))
        finally:
            harness.board.close()

    def test_fast_transfer_crc_retries_once_at_rom_clock(self):
        for occurrences, expected, resumed in ((1, 0, False), (2, -4, False),
                                                (1, 0, True), (2, -4, True)):
            with self.subTest(occurrences=occurrences, resumed=resumed):
                harness = self.make_harness(high_speed=True)
                try:
                    self.configure(harness)
                    self.format_card(harness)
                    self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
                    self.assertEqual(self.call(harness, 'fixture_high_speed', (PARENT_BUFFER,)), 0)
                    if resumed:
                        self.assertEqual(self.call(harness, 'fixture_resume'), 0)
                        self.assertEqual(self.call(harness, 'fixture_high_speed', (PARENT_BUFFER,)), 0)
                    harness.board.native.card_data_fault('sd0', json.dumps(dict(
                        direction='read', sector=0, after_sectors=0, occurrences=occurrences)))
                    value, result = self.call_result(harness, 'fixture_read', (0, 8, DATA_BUFFER))
                    self.assertEqual(value, expected)
                    commands = [t['value'] for t in result['transactions']
                                if t['operation'] == 'write' and t['address'] == HOST_BASE + 12]
                    self.assertEqual(commands.count(0x123a0037), 2)
                    self.assertEqual(self.host_state(harness)[1] & 4, 0)
                    self.assertEqual(self.host_state(harness)[2], TRANSFER_CLOCK | 7)
                    self.assertEqual(harness.read(PARENT_BUFFER, 4), bytes(4))
                finally:
                    harness.board.close()

    def test_cmd8_timeout_preserves_command_and_status(self):
        harness = self.make_harness(initialization_fault='reject_cmd8')
        self.configure(harness)
        self.assertEqual(self.call(harness, 'fixture_initialize'), -FM_SD_UNSUPPORTED_CARD)
        self.call(harness, 'fixture_command_status', (STATE_BUFFER,))
        self.assertEqual(struct.unpack('<3I', harness.read(STATE_BUFFER, 12)),
                         (8, 0x8000, 1))

    def test_each_initialization_wait_retains_its_last_sample_on_timeout(self):
        # The fixture's RAM-backed controller inputs are explicit; the Rust
        # emulator model is unchanged and executes the real driver code.
        cases = ((0, -2, 0xdfe00100), (1, -2, 0xdfe40003),
                 (2, -2, 0xdfe80441), (3, -2, 0xdfec0445),
                 (4, -2, 0xdff10000), (5, -8, 0xdf200000))
        for which, expected_result, expected_word in cases:
            with self.subTest(wait=which):
                harness = self.make_harness()
                try:
                    harness.write(DATA_BUFFER, bytes(0x80))
                    self.assertEqual(self.call(harness, 'fixture_fake_wait', (which, DATA_BUFFER)),
                                     expected_result)
                    actual = struct.unpack('<I', harness.read(0x1d01ff40, 4))[0]
                    self.assertEqual(actual, expected_word)
                    sample = struct.unpack('<I', harness.read(0x1d01ff44, 4))[0]
                    expected_sample = 0x10003 if which == 1 else expected_word & 0xffff
                    self.assertEqual(sample, expected_sample)
                finally:
                    harness.board.close()

    def test_no_card_is_refused_without_initialized_state(self):
        harness = self.make_harness(present=False)
        self.configure(harness)
        self.assertEqual(self.call(harness, 'fixture_initialize'),
                         -FM_SD_NO_CARD)
        self.assertEqual(self.card_state(harness)[:3], (0, 0, 0))
        self.assertEqual(self.call(harness, 'fixture_fat_mount'), -1)

    def test_argument_and_range_checks_do_not_disturb_the_card(self):
        harness = self.make_harness()
        self.assertEqual(self.call(harness, 'fixture_configure', (0, 0, 0, 0)),
                         -1)
        self.assertEqual(self.call(harness, 'fixture_initialize'),
                         -1)
        self.configure(harness)
        self.assertEqual(self.call(harness, 'fixture_read', (0, 1, DATA_BUFFER)),
                         -FM_SD_NOT_INITIALIZED)
        self.assertEqual(self.call(harness, 'fixture_initialize'), 0)
        self.assertEqual(self.call(harness, 'fixture_read', (0, 0, DATA_BUFFER)),
                         -FM_SD_INVALID_ARGUMENT)
        self.assertEqual(self.call(harness, 'fixture_read',
                                   (SECTORS - 1, 2, DATA_BUFFER)),
                         -FM_SD_ADDRESS_RANGE)
        self.assertEqual(self.call(harness, 'fixture_write',
                                   (SECTORS, 1, DATA_BUFFER)),
                         -FM_SD_ADDRESS_RANGE)
        self.assertEqual(self.call(harness, 'fixture_write', (0, 1, 0)),
                         -FM_SD_INVALID_ARGUMENT)
        self.assertEqual(self.card_state(harness)[0], 3)
        pattern = bytes((index * 17 + 13) & 0xff for index in range(512))
        harness.write(DATA_BUFFER, pattern)
        self.assertEqual(self.call(harness, 'fixture_write_sector',
                                   (500, DATA_BUFFER)), 0)
        self.assertEqual(self.call(harness, 'fixture_read_sector',
                                   (500, DATA_BUFFER)), 0)
        self.assertEqual(harness.read(DATA_BUFFER, 512), pattern)


FM_SD_NO_CARD = 6
FM_SD_UNSUPPORTED_CARD = 8
FM_SD_INVALID_ARGUMENT = 1
FM_SD_ADDRESS_RANGE = 7
FM_SD_NOT_INITIALIZED = 9


if __name__ == '__main__':
    unittest.main()
