"""Session listing through real stock requests, FAT32 and native SD IRQs.

Selected-entry fixture with mounted volume/RTOS queues, not a full boot.
No callee stubs, supplied storage results, camera or USB commands.
"""
import asyncio
import json
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import sd_card
from tools.emulator.prepare.harness import FirmwareHarness
from tools.emulator.fixtures.x70_110_storage import X70StorageFixture
from tools.firmware_registry import firmware_for_source
from tools.x70_session import Files
from fujimod.emulator.media import format_card


class NativeListingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(str(LIB / 'tests/fixture'))
        cls.manifest = modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}

    def setUp(self):
        payloads = [(int(r['address'], 16), (self.build / r['file']).read_bytes())
                    for r in self.manifest['regions']]
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__),
            sections=('kernel0', 'kernel1', 'section4', 'section5'), payloads=payloads,
            ram_fixture=((0xcc74c0, struct.pack('<2I', 0x60880, 0xf0860)),))
        # TARs have different sizes and a nonmatching file between them.
        self.storage = X70StorageFixture(self.h, {
            'FUJIMOD/REPORTS/R0000001.TAR': bytes(1024),
            'FUJIMOD/REPORTS/NOTE.TXT': b'not a report',
            'FUJIMOD/REPORTS/R0000002.TAR': bytes(2048),
            'FUJIMOD/REPORTS/RDIR.TAR/OTHER.TXT': b'directory matches wildcard',
            'EMPTY/SEED.TXT': b'',
        })
        self.open_storage()

    def open_storage(self):
        sd_card.storage_opened(lambda address, device: self.storage.call(address, (device,)), self.symbols)

    def word(self, name):
        return struct.unpack('<I', self.h.read(self.symbols[name], 4))[0]

    def request(self, pattern, skip=0):
        self.h.replace_payload(self.symbols['x70_file_path'], pattern.encode() + b'\0', reason='host listing pattern')
        self.h.replace_payload(self.symbols['x70_file_request'], struct.pack('<I', 8 | skip << 8), reason='host listing request')
        self.storage.call(self.symbols['session_test_service'])
        self.storage.pump()
        self.assertEqual(self.word('x70_file_request'), 0)
        self.assertEqual(self.word('x70_file_state'), 2)
        self.assertEqual(self.word('x70_file_status'), 0)
        self.assertEqual(self.word('x70_file_handle'), 0xffffffff)
        count = self.word('x70_file_bytes')
        self.assertLessEqual(count, 48)
        self.assertEqual(count % 24, 0)
        self.assertFalse(self.h._breakpoints, 'No stubs or synthetic callbacks')
        return self.h.read(self.symbols['x70_file_buf'], count) if count else b''

    def operation(self, op, path=None, data=None, count=0):
        if path is not None:
            self.h.replace_payload(self.symbols['x70_file_path'], path.encode() + b'\0', reason='host file path')
        if data is not None:
            self.h.replace_payload(self.symbols['x70_file_buf'], data, reason='host file buffer')
        self.storage.call(self.symbols['x70_file'], (op | count << 8,))
        self.storage.pump()
        self.assertEqual(self.word('x70_file_state'), 2)
        self.assertEqual(self.word('x70_file_status'), 0)
        return self.word('x70_file_bytes')

    def test_mount_abi_creates_seeks_reads_and_updates_without_replacing_other_bytes(self):
        api = self.storage.call(self.symbols['session_test_file_api'])
        self.assertEqual(self.h.read(api, 8), struct.pack('<2I', 0x314c4946, 3))
        self.operation(9, r'C:\NEW.BIN')
        self.operation(6, data=b'abcdefgh', count=8)
        self.operation(3)
        self.operation(5, r'C:\NEW.BIN')
        self.operation(11, data=struct.pack('<I', 3))
        self.operation(6, data=b'XYZ', count=3)
        self.operation(3)
        self.operation(1, r'C:\NEW.BIN')
        self.operation(11, data=struct.pack('<I', 2))
        self.assertEqual(self.operation(2, count=6), 6)
        self.assertEqual(self.h.read(self.symbols['x70_file_buf'], 6), b'cXYZgh')
        self.operation(3)
        self.operation(5, r'C:\NEW.BIN')
        self.operation(12, data=struct.pack('<I', 4))
        self.operation(1, r'C:\NEW.BIN')
        self.assertEqual(self.operation(2, count=4), 4)
        self.assertEqual(self.h.read(self.symbols['x70_file_buf'], 4), b'abcX')
        self.operation(3)
        self.assertEqual(self.request(r'C:\NEW.BIN'), struct.pack('<I20s', 4, b'NEW.BIN'))
        self.operation(9, r'C:\NEW.BIN')
        self.operation(3)
        self.assertEqual(self.request(r'C:\NEW.BIN'), struct.pack('<I20s', 0, b'NEW.BIN'))
        self.assertFalse(self.h._breakpoints, 'Real stock filesystem runs every operation')

    def test_empty_mount_writes_preserve_fat_chains(self):
        # Camera queue job 1794204050744037000: readbacks matched before
        # FFBOOT.BIN and FM_EXR2.BIN were found cross-linked.
        self.storage.replace_files({name: bytes(32) for name in
                                    ('FFBOOT.BIN', 'FFSYS.BIN', 'FM_EXR2.BIN')})
        for index, name in enumerate(('FFBOOT.BIN', 'FFSYS.BIN', 'FM_EXR2.BIN')):
            path = 'C:\\' + name
            self.operation(9, path)
            self.operation(3)
            self.assertEqual(struct.unpack_from('<I', self.request(path))[0], 0)
            self.operation(9, path)
            self.operation(11, data=bytes(4))
            self.operation(6, data=bytes([65 + index]) * 32, count=32)
            self.operation(3)
        medium = self.storage.card.medium()
        geometry = json.loads(medium.geometry())
        fat = medium.sector(geometry['fat_start'])
        self.assertGreaterEqual(struct.unpack_from('<I', fat, 0)[0] & 0x0fffffff, 0x0ffffff8)
        root = medium.sector(geometry['data_start'])
        entries = [root[i:i + 32] for i in range(0, 512, 32)]
        clusters = [struct.unpack_from('<H', row, 26)[0] for row in entries
                    if row[:11] in (b'FFBOOT  BIN', b'FFSYS   BIN', b'FM_EXR2 BIN')]
        self.assertEqual(len(set(clusters)), 3)
        for cluster in clusters:
            self.assertGreaterEqual(struct.unpack_from('<I', fat, cluster * 4)[0] & 0x0fffffff,
                                    0x0ffffff8)

    def test_mount_install_fat_survives_loss_of_camera_ram(self):
        # X70 1.10 camera queue run 1794204050744037000, 2026-11-09:
        # FFBOOT.BIN and FM_EXR2.BIN later shared a first cluster. These are
        # the install order; sizes and initial layout are synthetic inputs,
        # not a capture of that SD card.
        paths = [
            ('FFBOOT.BIN', 32), ('FFSYS.BIN', 32), ('FM_EXR2.BIN', 32),
            ('FUJIMOD/SYSTEM/STORE/2D732030.10A', 32),
            ('FUJIMOD/SYSTEM/STORE/427C0642.167', 32),
            ('FUJIMOD/SYSTEM/STORE/7D8E6DC8.DDF', 32),
            ('FUJIMOD/SYSTEM/STORE/B95662F0.59D', 32),
            ('FUJIMOD/SYSTEM/X70-110/A.JSN', 32),
            ('FUJIMOD/SYSTEM/X70-110/STATE.JSN', 32),
        ]
        initial = {
            'FFBOOT.BIN': b'a' * 32, 'FFSYS.BIN': b'b' * 32,
            'FM_EXR2.BIN': b'c' * 32,
            'FUJIMOD/SYSTEM/STORE/SEED.TXT': b'',
            'FUJIMOD/SYSTEM/X70-110/SEED.TXT': b'',
        }
        medium = format_card(initial.items(), sectors=0x400400, partition_start=64)
        payloads = [(int(r['address'], 16), (self.build / r['file']).read_bytes())
                    for r in self.manifest['regions']]
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__),
            sections=('kernel0', 'kernel1', 'section4', 'section5'), payloads=payloads,
            ram_fixture=((0xcc74c0, struct.pack('<2I', 0x60880, 0xf0860)),))
        self.storage = X70StorageFixture(self.h, {}, medium=medium)
        self.open_storage()
        for index, (name, size) in enumerate(paths):
            path = 'C:\\' + name.replace('/', '\\')
            payload = bytes([65 + index]) * size
            # Create/truncate and close; each mount write opens, seeks and
            # closes independently. The source is the host upload buffer.
            self.operation(9, path)
            self.operation(3)
            for offset in range(0, size, 65536):
                part = payload[offset:offset + 65536]
                entry = self.request(path)
                self.assertEqual(len(entry), 24)
                self.assertEqual(self.request(path, 1), b'')
                size_before, = struct.unpack_from('<I', entry)
                self.operation(9 if size_before == 0 else 5, path)
                self.operation(11, data=struct.pack('<I', offset))
                self.assertEqual(self.operation(6, data=part, count=len(part)), len(part))
                self.operation(3)

        def inspect(card):
            medium = card.medium()
            geometry = json.loads(medium.geometry())
            fat = b''.join(medium.sector(geometry['fat_start'] + i)
                           for i in range(geometry['fat_sectors']))
            self.assertGreaterEqual(struct.unpack_from('<I', fat, 0)[0] & 0x0fffffff, 0x0ffffff8)
            owners = {}
            files = {}

            def chain(cluster, owner):
                while 2 <= cluster < 0x0ffffff8:
                    self.assertLess(cluster, geometry['clusters'] + 2, owner)
                    self.assertNotIn(cluster, owners, (owner, owners.get(cluster), cluster))
                    owners[cluster] = owner
                    cluster = struct.unpack_from('<I', fat, cluster * 4)[0] & 0x0fffffff
                self.assertGreaterEqual(cluster, 0x0ffffff8, owner)

            def directory(cluster, prefix):
                chain(cluster, prefix or '/')
                # The fixture's directories occupy one cluster each.
                first = geometry['data_start'] + (cluster - 2) * geometry['sectors_per_cluster']
                raw = b''.join(medium.sector(first + i) for i in range(geometry['sectors_per_cluster']))
                for at in range(0, len(raw), 32):
                    row = raw[at:at + 32]
                    if row[0] == 0:
                        break
                    if row[0] == 0xe5 or row[11] == 0x0f or row[11] & 8:
                        continue
                    base = row[:8].decode('ascii').rstrip()
                    ext = row[8:11].decode('ascii').rstrip()
                    if base in ('.', '..'):
                        continue
                    name = prefix + base + ('.' + ext if ext else '')
                    child = struct.unpack_from('<H', row, 20)[0] << 16 | struct.unpack_from('<H', row, 26)[0]
                    if row[11] & 0x10:
                        directory(child, name + '/')
                    else:
                        files[name] = struct.unpack_from('<I', row, 28)[0]
                        if child:
                            chain(child, name)

            directory(geometry['root_cluster'], '')
            allocated = {i for i in range(2, geometry['clusters'] + 2)
                         if struct.unpack_from('<I', fat, i * 4)[0] & 0x0fffffff}
            self.assertEqual(allocated, set(owners), 'Lost or unreferenced FAT chains')
            for name, size in paths:
                self.assertEqual(files[name], size, name)

        inspect(self.storage.card)
        # Retain only completed SD sectors in a fresh board, discarding all
        # CPU and filesystem RAM as at a power cut after the final close.
        medium = self.storage.card.medium()
        fresh = FirmwareHarness(firmware=firmware_for_source(__file__),
            sections=('kernel0', 'kernel1', 'section4', 'section5'), payloads=payloads,
            ram_fixture=((0xcc74c0, struct.pack('<2I', 0x60880, 0xf0860)),))
        restarted = X70StorageFixture(fresh, {}, medium=medium)
        inspect(restarted.card)

    def test_mount_listing_includes_directory_attributes_and_preserves_file_only_api(self):
        self.operation(10, r'C:\FUJIMOD\REPORTS\*.*')
        count = self.word('x70_file_bytes')
        self.assertEqual(count, 48)
        # Page until the matching subdirectory arrives.
        found = []
        skip = 0
        while count:
            raw = self.h.read(self.symbols['x70_file_buf'], count)
            found.extend((raw[i+4:i+23].split(b'\0', 1)[0], raw[i+23]) for i in range(0, count, 24))
            skip += count // 24
            self.operation(10, r'C:\FUJIMOD\REPORTS\*.*', count=skip)
            count = self.word('x70_file_bytes')
        self.assertIn((b'RDIR.TAR', 0x10), found)
        self.assertEqual(self.request(r'C:\FUJIMOD\REPORTS\R*.TAR'),
                         struct.pack('<I20s', 1024, b'R0000001.TAR') + struct.pack('<I20s', 2048, b'R0000002.TAR'))

    def test_reports_sizes_files_only_drive_substitution_and_paging(self):
        pattern = r'X:\FUJIMOD\REPORTS\R*.TAR'
        first = struct.pack('<I20s', 1024, b'R0000001.TAR')
        second = struct.pack('<I20s', 2048, b'R0000002.TAR')
        self.assertEqual(self.request(pattern), first + second)
        self.assertEqual(self.h.read(self.symbols['x70_file_path'], 1), b'C')
        self.assertEqual(self.request(pattern, 1), second)
        self.assertEqual(self.request(pattern, 2), b'')
        self.assertEqual(self.request(pattern, 0xffffff), b'')
        self.assertIn((self.storage.FILE_QUEUE, 0x2c06), self.storage.commands)
        # One request, then lib/directory's own cursor: a find-next would share stock's (directory.c).
        self.assertNotIn((self.storage.FILE_QUEUE, 0x2c07), self.storage.commands)
        # The spare byte must never become part of a record.
        self.assertEqual(self.h.read(self.symbols['x70_file_buf'] + 48, 1), b'\0')

    def test_capacity_and_nonmatching_files(self):
        self.storage.replace_files({f'FUJIMOD/REPORTS/R000000{i}.TAR': bytes(i * 1024)
                                    for i in range(1, 4)})
        expected = [struct.pack('<I20s', i * 1024, f'R000000{i}.TAR'.encode()) for i in range(1, 4)]
        self.assertEqual(self.request(r'C:\FUJIMOD\REPORTS\R*.TAR'), b''.join(expected[:2]))
        self.assertEqual(self.request(r'C:\FUJIMOD\REPORTS\R*.TAR', 2), expected[2])
        self.assertEqual(self.request(r'C:\FUJIMOD\REPORTS\*.JSN'), b'')

    def test_empty_missing_and_root_folders(self):
        self.h.replace_payload(self.symbols['x70_file_path'], b'C:\\EMPTY\\SEED.TXT\0', reason='host delete seed for empty-folder fixture')
        self.storage.call(self.symbols['x70_file'], (7,))
        self.storage.pump()
        self.assertEqual(self.word('x70_file_state'), 2)
        for pattern in (r'C:\EMPTY\*.*', r'C:\MISSING\*.TAR', r'C:\FUJIMOD\ABSENT\R*.TAR'):
            with self.subTest(pattern=pattern):
                self.assertEqual(self.request(pattern), b'')
        self.storage.replace_files({'ROOT.TAR': bytes(3072)})
        self.assertEqual(self.request(r'C:\*.TAR'), struct.pack('<I20s', 3072, b'ROOT.TAR'))

    def test_long_directory_uses_shared_packet_packing(self):
        folder = 'ABCDEFGH/ABCDEFGH/ABCDEFGH/ABC'
        self.storage.replace_files({folder + '/R0000001.TAR': bytes(1024)})
        pattern = 'C:\\' + folder.replace('/', '\\') + r'\R*.TAR'
        self.assertEqual(self.request(pattern), struct.pack('<I20s', 1024, b'R0000001.TAR'))

    def test_pending_list_and_open_stream_are_refused(self):
        self.h.replace_payload(self.symbols['x70_file_path'], b'C:\\FUJIMOD\\REPORTS\\R*.TAR\0',
                               reason='host listing pattern')
        self.storage.call(self.symbols['x70_file'], (8,))
        self.assertEqual(self.word('x70_file_state'), 1)
        operations = self.word('x70_file_ops')
        self.assertEqual(self.storage.call(self.symbols['x70_file'], (8 | 1 << 8,)), 0)
        self.assertEqual(self.word('x70_file_enqueue_status'), 1)
        self.assertEqual(self.word('x70_file_ops'), operations)
        self.storage.pump()
        self.assertEqual(self.word('x70_file_state'), 2)
        self.h.replace_payload(self.symbols['x70_file_handle'], struct.pack('<I', 7),
                               reason='open stream ownership fixture')
        self.assertEqual(self.storage.call(self.symbols['x70_file'], (8,)), 0)
        self.assertEqual(self.word('x70_file_state'), 3)
        self.assertEqual(self.word('x70_file_status'), 0xfffffff0)
        self.assertEqual(self.word('x70_file_handle'), 7)

    def test_session_listing_refuses_a_pending_cardio_scan(self):
        self.storage.call(self.symbols['session_test_cardio_list'])
        self.h.replace_payload(self.symbols['x70_file_path'], b'C:\\FUJIMOD\\REPORTS\\R*.TAR\0',
                               reason='competing host listing pattern')
        self.storage.call(self.symbols['x70_file'], (8,))
        self.assertEqual(self.word('x70_file_state'), 3)
        self.assertEqual(self.word('x70_file_status'), 0xfffffff0)
        self.storage.pump()
        self.assertEqual(self.request(r'C:\FUJIMOD\REPORTS\R*.TAR'),
                         struct.pack('<I20s', 1024, b'R0000001.TAR') +
                         struct.pack('<I20s', 2048, b'R0000002.TAR'))

    def test_python_client_uses_the_native_protocol(self):
        async def read(address, size): return self.h.read(address, size)
        async def write(address, data): self.h.replace_payload(address, data, reason='host file protocol input')
        async def call(entry, argument): return self.storage.call(entry, (argument,))
        async def progress(_): self.storage.pump()
        async def check():
            files = Files(self.manifest, write, read, call)
            self.assertEqual(await files.list(r'C:\FUJIMOD\REPORTS\R*.TAR', 1, sleep=progress),
                             [dict(bytes=2048, name='R0000002.TAR')])
            self.assertEqual(await files.list(r'C:\MISSING\*.TAR', sleep=progress), [])
        asyncio.run(check())

    def test_python_restore_exact_bytes_and_absence(self):
        async def read(address, size): return self.h.read(address, size)
        async def write(address, data): self.h.replace_payload(address, data, reason='host restore input')
        async def call(entry, argument): return self.storage.call(entry, (argument,))
        async def progress(_): self.storage.pump()
        async def check():
            files = Files(self.manifest, write, read, call)
            path = r'C:\FUJIMOD\REPORTS\NOTE.TXT'
            for data in (b'A' * 140, b'short', b'', b'new contents'):
                await files.restore(path, data, sleep=progress)
                self.assertEqual((await files.list(path, sleep=progress))[0]['bytes'], len(data))
                if data:
                    self.assertEqual(await files.fetch(path, sleep=progress), data)
            await files.restore(path, None, sleep=progress)
            with self.assertRaises(FileNotFoundError):
                await files.fetch(path, sleep=progress)
            await files.restore(path, None, sleep=progress)
        asyncio.run(check())
        self.assertFalse(self.h._breakpoints)

    def test_pending_callback_blocks_teardown_then_restore_after_stop(self):
        async def read(address, size): return self.h.read(address, size)
        async def write(address, data): self.h.replace_payload(address, data, reason='host restore input')
        async def call(entry, argument): return self.storage.call(entry, (argument,))
        async def progress(_): self.storage.pump()
        path = r'C:\FUJIMOD\REPORTS\NOTE.TXT'
        self.h.replace_payload(self.symbols['x70_file_path'], path.encode() + b'\0', reason='pending native read')
        self.storage.call(self.symbols['x70_file'], (1,))
        self.assertGreater(self.storage.call(self.symbols['x70_lifetime_teardown'], (0,)), 0)
        self.storage.pump()
        self.assertEqual(self.storage.call(self.symbols['x70_lifetime_teardown'], (0,)), 0)
        async def check():
            files = Files(self.manifest, write, read, call)
            self.assertEqual(await files._file(3, sleep=progress), (True, 0))
            await files.restore(path, b'after teardown', sleep=progress)
            self.assertEqual(await files.fetch(path, sleep=progress), b'after teardown')
        asyncio.run(check())
        self.assertEqual(self.storage.call(self.symbols['x70_lifetime_teardown'], (0,)), 0)

    def test_cardio_uses_the_same_directory_requests(self):
        self.assertEqual(self.storage.call(self.symbols['session_test_cardio_list']), 0)
        self.storage.pump()
        state, op, status = struct.unpack('<3I', self.h.read(self.symbols['test_cardio_job'], 12))
        self.assertEqual((state, op, status), (2, 1, 0))
        self.assertEqual(self.request(r'C:\FUJIMOD\REPORTS\R*.TAR', 1),
                         struct.pack('<I20s', 2048, b'R0000002.TAR'))


if __name__ == '__main__':
    unittest.main()
