"""Actual A32 callbacks, with declared asynchronous service boundaries."""
from pathlib import Path
import struct
import sys
import unittest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import sd_card
from decomp.mods.lib.tests import build_mode
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness

STALE_MEDIUM = 2                 # enum FM_CardioMediumStatus


class CardHarness(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if build_mode.disabled():
            raise unittest.SkipTest(build_mode.REASON)
        cls.build = modtest.runtime(LIB / 'tests/fixture')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        payloads = [(int(r['address'], 16), (self.build / r['file']).read_bytes()) for r in self.manifest['regions']]
        self.h = FirmwareHarness(firmware='x70-110', sections=('kernel0', 'kernel1', 'section4', 'section5'),
            payloads=payloads, ram_fixture=(), devices=(system_timers(),))
        self.queue = []
        for name in ('storage_open_file_async', 'storage_read_async_wrapper', 'storage_write_file_async',
                     'storage_entry_async', 'storage_submit_handle', 'storage_seek_async'):
            def enqueue(context, name=name):
                self.queue.append((name, [context.arg(i) for i in range(5)]))
                return 0
            self.h.stub(self.symbols[name], enqueue, label='asynchronous service boundary: ' + name)
        self.h.stub(self.symbols['storage_current_drive_wrapper'], ord('C'), label='mounted drive')
        self.h.stub(self.symbols['storage_check_media_ready'], 0, label='declared media readiness')
        self.h.stub(self.symbols['dispatch_current_task'], 7, label='requesting task')
        self.now = 0x10000
        self.h.stub(self.symbols['dispatch_elapsed_milliseconds'], lambda context: self.now,
                    label='stock tick clock (ms)')
        device = self.h.alloc(0x200)
        self.device = device
        self.h.write(device + 0x114, struct.pack('<I', 1))
        self.h.write(self.symbols['storage_context_slot'], struct.pack('<I', device))
        self.folder = self.h.alloc(1, data=b'\0')
        self.name = self.h.alloc(16, data=b'BATTERY.REG\0')
        self.data = self.h.alloc(2048)
        self.job = self.symbols['cardio_fixture_job']
        sd_card.storage_opened(self.call, self.symbols)
        self.medium = self.call('FM_CardioCurrentMedium')
        self.assertEqual(self.medium, 1)

    def tearDown(self):
        self.h.board.close()

    def call(self, name, *args):
        # The first logged line clears the log's 39 KB store, four instructions a byte.
        result = self.h.call(self.symbols.get(name, name), args, max_instructions=400000)
        self.assertTrue(result['returned'], result['failure'])
        return result['return_value']

    def callback(self, name, *result):
        actual, args = self.queue.pop(0)
        self.assertEqual(actual, name)
        self.call(args[0], *result)
        return args

    def state(self):
        return struct.unpack('<3I', self.h.read(self.job, 12))


class CardRequests(CardHarness):
    def test_media_epoch_advances_once_per_observed_removal(self):
        present = lambda value: self.h.write(self.device + 0x114, struct.pack('<i', value))
        self.assertEqual(self.call('FM_Cardio_mediaEpoch'), 0)
        self.assertEqual(self.call('FM_Cardio_ready'), 1)
        present(-1)
        self.assertEqual(self.call('FM_Cardio_ready'), 0)
        self.assertEqual(self.call('FM_Cardio_mediaEpoch'), 1)
        self.assertEqual(self.call('FM_Cardio_mediaEpoch'), 1)
        present(1)
        self.assertEqual(self.call('FM_Cardio_mediaEpoch'), 1)
        present(-1)
        self.assertEqual(self.call('FM_Cardio_mediaEpoch'), 2)

    def test_writes_for_the_removed_sd_card_are_refused_and_new_ones_run(self):
        # An SD card removed and another one inserted: writes and deletes of
        # the first one's data end FAILED with -19 without a request.
        present = lambda value: self.h.write(self.device + 0x114, struct.pack('<i', value))
        present(-1)
        self.assertEqual(self.call('FM_Cardio_ready'), 0)
        self.assertEqual(self.call('FM_CardioCurrentMedium'), 0)
        self.assertEqual(self.call('FM_CardioCurrentMount'), 0)
        present(1)
        self.assertEqual(self.call('FM_CardioCheckMedium', self.medium), STALE_MEDIUM)
        self.assertEqual(self.call('FM_Cardio_write', self.job, self.medium, self.folder, self.name, self.data, 16), 0)
        self.assertEqual(self.state(), (3, 3, 0xffffffed))
        self.assertEqual(self.queue, [], 'a refused write issues no storage request')
        self.assertEqual(self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 16, 0), 0)
        self.assertEqual(self.state(), (3, 4, 0xffffffed))
        sent = []
        self.h.stub(self.symbols['storage_send_request_packet'], lambda context: sent.append(1) or 0,
                    label='stock request packet (a delete)')
        self.assertEqual(self.call('FM_Cardio_delete', self.job, self.medium, self.folder, self.name), 0)
        self.assertEqual(self.state(), (3, 5, 0xffffffed))
        self.assertEqual((self.queue, sent), ([], []), 'a refused delete issues no storage request')
        self.assertEqual(self.call('FM_Cardio_read', self.job, self.folder, self.name, self.data, 64), 0)
        self.assertEqual(self.state()[0], 1)
        self.assertEqual(self.queue[0][0], 'storage_open_file_async', 'reads of the new SD card run')
        self.callback('storage_open_file_async', 6, 0)
        medium = self.call('FM_CardioCurrentMedium')
        self.assertEqual(medium, self.medium + 1)
        self.assertEqual(self.call('FM_Cardio_write', self.job, medium, self.folder, self.name, self.data, 16), 0)
        self.callback('storage_open_file_async', 0, 9)
        self.callback('storage_write_file_async', 0, 16)
        self.callback('storage_entry_async', 0)
        self.assertEqual(self.state(), (2, 3, 0), 'writes of the new SD card run')

    def remove(self, reinsert=True):
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.assertEqual(self.call('FM_CardioCheckMedium', self.medium), STALE_MEDIUM)
        if self.state()[0] == 1:
            self.assertEqual(self.call('FM_Cardio_busy'), 1)
            self.assertEqual(self.call('x70_lifetime_live'), 1, 'retain the outstanding callback until it returns')
        if reinsert:
            self.h.write(self.device + 0x114, struct.pack('<i', 1))

    def assert_refused(self, op):
        self.assertEqual(self.state(), (3, op, 0xffffffed))
        self.assertEqual(self.call('FM_Cardio_busy'), 0)
        self.assertEqual(self.call('x70_lifetime_live'), 0, 'refusal must drain its callback ownership')
        self.assertEqual(self.queue, [], 'no further mutation or close may be queued')

    def test_writes_and_deletes_for_a_removed_sd_card_fail_even_while_empty(self):
        self.call('FM_Cardio_ready')
        self.remove(reinsert=False)
        for name, op, extra in (('FM_Cardio_write', 3, (self.data, 16)),
                                ('FM_Cardio_writeAt', 4, (self.data, 16, 0)),
                                ('FM_Cardio_delete', 5, ())):
            self.assertEqual(self.call(name, self.job, self.medium, self.folder, self.name, *extra), 0)
            self.assert_refused(op)

    def folder_requests(self):
        """Folder requests (0x2c1e) as the storage task reads them: the payload's
        callback and path, read when the request is served, not when it is sent."""
        packets = []

        def send(context):
            packets.append(struct.unpack('<HBBII', self.h.read(context.arg(0), 12)))
            return 0
        self.h.stub(self.symbols['storage_send_request_packet'], send, label='queued request boundary')
        return packets

    def serve_folder(self, packet, status):
        code, category, length, size, pointer = packet
        self.assertEqual((code, category, length, size), (0x2c1e, 7, 0x69, 40))
        callback = struct.unpack('<I', self.h.read(pointer, 4))[0]
        self.call(callback, status)

    def test_folder_request_payload_survives_until_callback(self):
        # X-E2S 1.11, 2026-11-30: stock storage_submit_name's stack payload was
        # read after its frame was gone; the folder was made, the callback never ran.
        packets = self.folder_requests()
        folder = self.h.alloc(16, data=b'BACKUP\0')
        self.call('FM_Cardio_writeAt', self.job, self.medium, folder, self.name, self.data, 16, 0)
        code, category, length, size, pointer = packets[0]
        persistent = self.symbols['folder_request']
        self.assertTrue(persistent <= pointer < persistent + 4 * 40, hex(pointer))
        self.assertEqual(self.h.read(pointer + 4, 10), b'C:\\BACKUP\0')
        self.serve_folder(packets[0], 0)
        self.assertEqual(self.queue[0][0], 'storage_open_file_async')

    def test_removal_between_mkdir_and_open_refuses_the_open(self):
        packets = self.folder_requests()
        folder = self.h.alloc(16, data=b'FUJIMOD\0')
        self.call('FM_Cardio_write', self.job, self.medium, folder, self.name, self.data, 16)
        self.remove()
        self.serve_folder(packets[0], 0)
        self.assert_refused(3)

    def test_removal_between_mkdir_levels_refuses_the_next_mkdir(self):
        packets = self.folder_requests()
        folder = self.h.alloc(32, data=b'FUJIMOD\\SETTINGS\0')
        self.call('FM_Cardio_write', self.job, self.medium, folder, self.name, self.data, 16)
        self.remove()
        self.serve_folder(packets[0], 0)
        self.assert_refused(3)
        self.assertEqual(len(packets), 1)

    def test_removal_between_open_and_write_refuses_without_close(self):
        self.call('FM_Cardio_write', self.job, self.medium, self.folder, self.name, self.data, 16)
        self.remove()
        self.callback('storage_open_file_async', 0, 9)
        self.assert_refused(3)

    def test_removal_between_open_and_seek_refuses_without_close(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 16, 0)
        self.remove()
        self.callback('storage_open_file_async', 0, 9)
        self.assert_refused(4)

    def test_removal_before_missing_file_fallback_refuses_the_create(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 16, 0)
        self.remove()
        self.callback('storage_open_file_async', 6, 0)
        self.assert_refused(4)

    def test_removal_between_seek_and_write_refuses_without_close(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 16, 0)
        self.callback('storage_open_file_async', 0, 9)
        self.remove()
        self.callback('storage_seek_async', 0)
        self.assert_refused(4)

    def test_removal_between_write_and_close_refuses_the_close(self):
        self.call('FM_Cardio_write', self.job, self.medium, self.folder, self.name, self.data, 16)
        self.callback('storage_open_file_async', 0, 9)
        self.remove()
        self.callback('storage_write_file_async', 0, 16)
        self.assert_refused(3)

    def test_close_completion_after_removal_cannot_publish_success(self):
        self.call('FM_Cardio_write', self.job, self.medium, self.folder, self.name, self.data, 16)
        self.callback('storage_open_file_async', 0, 9)
        self.callback('storage_write_file_async', 0, 16)
        self.remove()
        self.callback('storage_entry_async', 0)
        self.assert_refused(3)

    def test_root_write_seeks_then_writes_and_waits_for_close(self):
        self.assertEqual(self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 2048, 2048), 0)
        self.assertEqual(self.h.read(self.queue[0][1][1], 15), b'C:\\BATTERY.REG\0')
        self.assertEqual(self.queue[0][1][2], 2)
        self.callback('storage_open_file_async', 0, 9)
        self.assertEqual(self.queue[0][1][1:], [9, 1, 0, 0])
        self.callback('storage_seek_async', 0)
        self.assertEqual(self.queue[0][1][1:], [9, 2048, 0, 0])
        self.callback('storage_seek_async', 0)
        self.assertEqual(self.queue[0][1][1:4], [9, 2048, self.data])
        self.callback('storage_write_file_async', 0, 2048)
        self.assertEqual(self.state()[0], 1)
        self.callback('storage_entry_async', 0)
        self.assertEqual(self.state()[0], 2)

    def test_seek_failure_closes_without_writing(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 2048, 2048)
        self.callback('storage_open_file_async', 0, 9)
        self.callback('storage_seek_async', 0)
        self.callback('storage_seek_async', 5)
        self.callback('storage_submit_handle', 0)
        self.assertEqual((self.state()[0], self.state()[2]), (3, 5))
        self.assertFalse(self.queue)

    def test_claimed_job_blocks_a_second_producer_until_completion_is_published(self):
        self.job = self.h.alloc(256)
        self.call('FM_Cardio_read', self.job, self.folder, self.name, self.data, 2048)
        # Ownership remains exclusive even between claim and BUSY publication,
        # or between completion preparation and release of the active pointer.
        self.h.write(self.job, struct.pack('<I', 2))
        other = self.h.alloc(256)
        self.assertEqual(self.call('FM_Cardio_busy'), 1)
        self.assertEqual(self.call('FM_Cardio_read', other, self.folder, self.name, self.data, 2048), 0xffffffff)
        self.assertEqual(len(self.queue), 1)
        self.callback('storage_open_file_async', 6, 0)
        self.assertEqual(self.call('FM_Cardio_busy'), 0)

    def test_abandon_of_an_old_job_keeps_the_current_owner(self):
        self.call('FM_Cardio_read', self.job, self.folder, self.name, self.data, 2048)
        other = self.h.alloc(256)
        self.call('FM_Cardio_abandon', other)
        self.assertEqual(self.call('FM_Cardio_busy'), 1)
        self.assertEqual(struct.unpack('<I', self.h.read(self.symbols['FM_cardioActive'], 4))[0], self.job)

    def test_range_write_creates_only_a_missing_file_at_offset_zero(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 2048, 0)
        self.assertEqual(self.queue[0][1][2], 2)
        self.callback('storage_open_file_async', 6, 0)
        self.assertEqual(self.queue[0][1][2], 1)
        self.callback('storage_open_file_async', 0, 9)
        # A new write-mode stream starts at 0: no seek records cluster 0.
        self.assertEqual(self.queue[0][1][1:4], [9, 2048, self.data])
        self.callback('storage_write_file_async', 0, 2048)
        self.callback('storage_entry_async', 0)
        self.assertEqual(self.state()[0], 2)

    def test_range_write_rewrites_an_empty_file_in_create_mode(self):
        # Stock append-open of an empty file links its first cluster through
        # reserved FAT entry 0; the probe seek to 1 fails only for that file.
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 2048, 0)
        self.callback('storage_open_file_async', 0, 9)
        self.assertEqual(self.queue[0][1][1:], [9, 1, 0, 0])
        self.callback('storage_seek_async', 31)
        self.assertEqual(self.queue[0][0], 'storage_entry_async')
        self.assertEqual(self.queue[0][1][1:4], [9, 0, 0])
        self.callback('storage_entry_async', 0)
        self.assertEqual(self.queue[0][1][2], 1)
        self.callback('storage_open_file_async', 0, 10)
        self.assertEqual(self.queue[0][0], 'storage_write_file_async')
        self.assertEqual(self.queue[0][1][1:4], [10, 2048, self.data])
        self.callback('storage_write_file_async', 0, 2048)
        self.callback('storage_entry_async', 0)
        self.assertEqual(self.state()[0], 2)
        self.assertFalse(self.queue)

    def test_range_write_never_appends_past_an_empty_file(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 2048, 2048)
        self.callback('storage_open_file_async', 0, 9)
        self.callback('storage_seek_async', 31)
        self.callback('storage_submit_handle', 0)
        self.assertEqual((self.state()[0], self.state()[2]), (3, 31))
        self.assertFalse(self.queue)

    def test_range_write_never_creates_a_missing_file_with_a_gap(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 2048, 2048)
        self.callback('storage_open_file_async', 6, 0)
        self.assertEqual((self.state()[0], self.state()[2]), (3, 6))
        self.assertFalse(self.queue)

    def test_range_write_does_not_retry_other_open_errors_in_truncating_mode(self):
        self.call('FM_Cardio_writeAt', self.job, self.medium, self.folder, self.name, self.data, 2048, 0)
        self.callback('storage_open_file_async', 5, 0)
        self.assertEqual((self.state()[0], self.state()[2]), (3, 5))
        self.assertFalse(self.queue)

    def test_delete_payload_survives_until_callback(self):
        self.h.write(self.device + 0x1f6, b"\x01")
        packets = []
        def send(context):
            packets.append(self.h.read(context.arg(0), 12))
            return 0
        self.h.stub(self.symbols['storage_send_request_packet'], send, label='queued request boundary')
        self.assertEqual(self.call('FM_Cardio_delete', self.job, self.medium, self.folder, self.name), 0)
        self.assertEqual(self.h.read(self.device + 0x1f6, 1), b'\0')
        code, category, length, size, pointer = struct.unpack('<HBBII', packets[0])
        self.assertEqual((code, category, length, size), (0x2c0a, 7, 0x69, 56))
        callback = struct.unpack('<I', self.h.read(pointer, 4))[0]
        self.assertEqual(self.h.read(pointer + 4, 15), b'C:\\BATTERY.REG\0')
        self.assertEqual(self.state()[0], 1)
        self.call(callback, 0)
        self.assertEqual(self.state()[0], 2)

    def test_delete_rejects_wildcard_and_directory_names(self):
        for name in (b'*.REG\0', b'..\0', b'X\\Y\0', b'\0'):
            pointer = self.h.alloc(16, data=name)
            self.assertEqual(self.call('FM_Cardio_delete', self.job, self.medium, self.folder, pointer), 0xffffffff)

    def test_delete_readiness_failure_preserves_cancellation_and_sends_no_packet(self):
        self.h.write(self.device + 0x1f6, b'\x01')
        self.h.remove(self.symbols['storage_check_media_ready'])
        self.h.stub(self.symbols['storage_check_media_ready'], 5, label='unready media')
        packets = []
        def send(context):
            packets.append(context.arg(0))
            return 0
        self.h.stub(self.symbols['storage_send_request_packet'], send, label='queued request boundary')
        self.assertEqual(self.call('FM_Cardio_delete', self.job, self.medium, self.folder, self.name), 0)
        self.assertEqual((self.state()[0], self.state()[2]), (3, 5))
        self.assertEqual(self.h.read(self.device + 0x1f6, 1), b'\x01')
        self.assertFalse(packets)


class CardJobIdentity(CardHarness):
    """Fake card layer: late, lost and swapped-card completions (audit R8)."""
    GENERATION = 128                    # offsetof(struct FM_CardioJob, generation)

    def word(self, name):
        return struct.unpack('<I', self.h.read(self.symbols[name], 4))[0]

    def job_state(self, job):
        state, op, status = struct.unpack('<3I', self.h.read(job, 12))
        length = struct.unpack('<I', self.h.read(job + 20, 4))[0]
        return state, status, length

    def generation(self, job):
        return struct.unpack('<I', self.h.read(job + self.GENERATION, 4))[0]

    def read(self, job, data):
        return self.call('FM_Cardio_read', job, self.folder, self.name, data, 64)

    def complete_read(self, handle, text):
        self.callback('storage_open_file_async', 0, handle)
        name, args = self.queue[0]
        self.assertEqual((name, args[1]), ('storage_read_async_wrapper', handle))
        self.h.write(args[3], text)
        self.callback('storage_read_async_wrapper', 0, len(text))
        self.callback('storage_entry_async', 0)

    def test_normal_read_completes_and_jobs_get_new_generations(self):
        self.assertEqual(self.read(self.job, self.data), 0)
        first = self.generation(self.job)
        self.assertNotEqual(first, 0)
        self.complete_read(9, b'{"a":1}')
        self.assertEqual(self.job_state(self.job), (2, 0, 7))
        self.assertEqual(self.h.read(self.data, 8), b'{"a":1}\0')
        self.assertEqual((self.call('FM_Cardio_busy'), self.call('x70_lifetime_live')), (0, 0))
        self.assertEqual(self.read(self.job, self.data), 0)
        self.assertEqual(self.generation(self.job), first + 1)

    def test_late_completion_after_abandon_is_dropped_and_buffers_stay_owned(self):
        self.read(self.job, self.data)
        self.call('FM_Cardio_abandon', self.job)
        self.assertEqual(self.job_state(self.job)[:2], (3, 0xffffffff))
        # Stock may still fill the abandoned buffer: no new job until it returns.
        self.assertEqual(self.call('FM_Cardio_busy'), 1)
        other, buffer = self.h.alloc(256), self.h.alloc(64)
        self.assertEqual(self.read(other, buffer), 0xffffffff)
        # The late open succeeds: its handle is closed, nothing else is issued.
        self.callback('storage_open_file_async', 0, 9)
        name, args = self.queue[0]
        self.assertEqual((name, args[1]), ('storage_entry_async', 9))
        self.assertEqual(self.call('FM_Cardio_busy'), 1)
        self.callback('storage_entry_async', 0)
        self.assertEqual(self.queue, [])
        self.assertEqual(self.call('FM_Cardio_busy'), 0)
        self.assertEqual(self.job_state(self.job)[:2], (3, 0xffffffff), 'the abandoned job never completes')
        self.assertEqual(self.word('FM_cardioStale'), 2)
        self.assertEqual(self.call('x70_lifetime_live'), 0)
        self.assertEqual(self.read(other, buffer), 0)
        self.complete_read(10, b'NEW')
        self.assertEqual(self.job_state(other), (2, 0, 3))

    def test_late_callbacks_of_a_timed_out_job_never_complete_the_next_job(self):
        self.read(self.job, self.data)
        self.assertEqual(self.call('FM_Cardio_busy'), 1)   # loaders sample every tick
        self.now += 39000
        self.assertEqual(self.call('FM_Cardio_busy'), 1)
        self.now += 2000
        self.assertEqual(self.call('FM_Cardio_busy'), 0, 'the watchdog frees the queue')
        self.assertEqual(self.job_state(self.job)[:2], (3, 0xffffffec))
        self.assertEqual(self.word('FM_cardioTimeouts'), 1)
        other, buffer = self.h.alloc(256), self.h.alloc(64)
        self.assertEqual(self.read(other, buffer), 0)
        self.assertNotEqual(self.generation(other), self.generation(self.job))
        # Old open (succeeds late), then the new job's own open.
        self.callback('storage_open_file_async', 0, 9)
        self.assertEqual(self.job_state(other), (1, 0, 0), 'a late callback must not touch the current job')
        self.callback('storage_open_file_async', 0, 10)
        self.callback('storage_entry_async', 0)          # the old job's close
        self.assertEqual(self.job_state(other), (1, 0, 0))
        name, args = self.queue[0]
        self.assertEqual((name, args[1]), ('storage_read_async_wrapper', 10))
        self.h.write(args[3], b'MINE')
        self.callback('storage_read_async_wrapper', 0, 4)
        self.callback('storage_entry_async', 0)
        self.assertEqual(self.job_state(other), (2, 0, 4))
        self.assertEqual(self.h.read(buffer, 5), b'MINE\0')
        self.assertEqual(self.job_state(self.job)[:2], (3, 0xffffffec))
        self.assertEqual(self.call('x70_lifetime_live'), 0)

    def test_never_completing_job_does_not_wedge_later_io(self):
        for job in (self.job, self.h.alloc(256), self.h.alloc(256)):
            self.assertEqual(self.read(job, self.data), 0)
            self.call('FM_Cardio_ready')
            self.now += 40001
            self.assertEqual(self.call('FM_Cardio_busy'), 0)
            self.assertEqual(self.job_state(job)[:2], (3, 0xffffffec))
        self.assertEqual(self.word('FM_cardioTimeouts'), 3)
        # Banks of lost requests are reserved for 120 s, then reused.
        self.call('FM_Cardio_busy')
        self.now += 120001
        self.call('FM_Cardio_busy')
        for _ in range(5):
            job = self.h.alloc(256)
            self.queue.clear()
            self.assertEqual(self.read(job, self.data), 0)
            self.complete_read(9, b'OK')
            self.assertEqual(self.job_state(job), (2, 0, 2))

    def test_abandoned_job_that_never_returns_frees_the_queue_after_the_hold(self):
        self.read(self.job, self.data)
        self.call('FM_Cardio_abandon', self.job)
        self.call('FM_Cardio_mediaEpoch')
        self.now += 5000
        self.assertEqual(self.call('FM_Cardio_busy'), 1)
        self.now += 5001
        self.assertEqual(self.call('FM_Cardio_busy'), 0)
        other, buffer = self.h.alloc(256), self.h.alloc(64)
        self.assertEqual(self.read(other, buffer), 0)
        self.callback('storage_open_file_async', 6, 0)   # the old job's open, failing late
        self.assertEqual(self.job_state(other), (1, 0, 0))
        self.complete_read(10, b'B')
        self.assertEqual(self.job_state(other), (2, 0, 1))

    def test_card_removed_mid_write_then_late_callback(self):
        self.call('FM_Cardio_ready')
        self.call('FM_Cardio_write', self.job, self.medium, self.folder, self.name, self.data, 16)
        self.callback('storage_open_file_async', 0, 9)
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.assertEqual(self.call('FM_Cardio_ready'), 0)
        self.call('FM_Cardio_abandon', self.job)        # recipes, on removal
        self.callback('storage_write_file_async', 0, 16)
        self.assertEqual(self.queue, [], 'no close of a write handle after removal')
        self.assertEqual((self.call('FM_Cardio_busy'), self.call('x70_lifetime_live')), (0, 0))
        self.assertEqual(self.job_state(self.job)[:2], (3, 0xffffffff))

    def test_card_swapped_mid_write_late_open_is_not_closed_onto_the_new_card(self):
        self.call('FM_Cardio_ready')
        self.call('FM_Cardio_write', self.job, self.medium, self.folder, self.name, self.data, 16)
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.call('FM_Cardio_ready')
        self.call('FM_Cardio_abandon', self.job)
        self.h.write(self.device + 0x114, struct.pack('<i', 1))
        other, buffer = self.h.alloc(256), self.h.alloc(64)
        self.assertEqual(self.read(other, buffer), 0xffffffff, 'the old request still owns the queue')
        self.callback('storage_open_file_async', 0, 9)
        self.assertEqual(self.queue, [])
        self.assertEqual(self.read(other, buffer), 0, 'reads of the new card run')
        self.complete_read(11, b'NEWCARD')
        self.assertEqual(self.job_state(other), (2, 0, 7))
        self.assertEqual(self.job_state(self.job)[:2], (3, 0xffffffff))
