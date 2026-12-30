"""X-T1 stock drawing inputs needed by the resource adapter."""
import struct
import unittest

from emulator.boards.boot_profile import resolve_boot
from tools.emulator.prepare.harness import FirmwareHarness


class Xt1StockResourceAbiTests(unittest.TestCase):
    def setUp(self):
        profile = resolve_boot('xt1-552', overlays=())
        self.harness = FirmwareHarness(
            profile=profile, stock_units=('overlay46',),
            sections=('stream-0016025c', 'stream-0038025c', 'overlay46'), ram_fixture=(),
        )
        self.addCleanup(self.harness.board.close)

    def test_item_initializer_uses_target_record_and_color_sentinels(self):
        # overlay46 0x019755bc: a stock 0x40-byte resource item, surrounded
        # by sentinels to detect an incorrectly inferred record extent.
        storage = self.harness.alloc(0x48, data=b'\xa5' * 0x48)
        item = storage + 4
        result = self.harness.call(0x019755bc, (item,), max_instructions=1000,
                                   allowed_stores=((item, item + 0x40),))
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        data = self.harness.read(storage, 0x48)
        self.assertEqual(data[:4], b'\xa5' * 4)
        self.assertEqual(data[-4:], b'\xa5' * 4)
        self.assertEqual(struct.unpack_from('<I', data, 4 + 0x00)[0], 0)
        self.assertEqual(struct.unpack_from('<I', data, 4 + 0x04)[0], 0x10)
        self.assertEqual(struct.unpack_from('<4I', data, 4 + 0x30),
                         (0xa6, 0xff, 0xa6, 0xff))

    def test_color_setter_uses_two_indices_and_alpha_values(self):
        # overlay46 0x01a53f5c selects two RGB triples from 0x00a30920.
        # Distinct indexes and alpha values expose swapped argument order.
        item = self.harness.alloc(0xd4, data=b'\xa5' * 0xd4)
        first, second = 1, 4
        palette = self.harness.read(0x00a30920, 3 * (second + 1))
        result = self.harness.call(0x01a53f5c, (item, first, 0x35, second, 0x96),
                                   max_instructions=1000,
                                   allowed_stores=((item + 0x57, item + 0x5f),))
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(self.harness.read(item + 0x57, 8),
                         palette[3 * first:3 * first + 3] + b'\x35' +
                         palette[3 * second:3 * second + 3] + b'\x96')

    def test_fn_mapper_reads_current_operation_from_frame_state(self):
        # 0x0100f3d4 loads 0x00c46e68 itself; the caller argument is not
        # its operation input. The range and return keys are stock behavior.
        for operation in range(9):
            with self.subTest(operation=operation):
                self.harness.write(0x00c46e68, bytes((operation,)))
                result = self.harness.call(0x0100f3d4, (0xff,), max_instructions=1000)
                self.assertTrue(result['returned'], result)
                self.assertIsNone(result['failure'], result)
                self.assertEqual(result['return_value'],
                                 0x189 + operation if 1 <= operation <= 7 else 0x189)

    def test_native_text_queue_encodes_and_calls_target_creator(self):
        # 0x01a54b08 owns the 50-slot cache and calls the target object
        # creator. Stub only that boundary to inspect the queued arguments.
        text = self.harness.alloc(16, data=b'A\0B\0\0\0')
        self.harness.write(0x0180de48, b'\0')
        self.harness.write(0x0180eb3c, struct.pack('<HH', 17, 33))
        calls = []
        self.harness.stub(0x01a54108,
            lambda caller: calls.append(tuple(caller.arg(i) for i in range(8))) or 0,
            label='capture native resource creation')
        result = self.harness.call(0x01a54b08, (text, 2, 0xffff, 0xffff, 0xffff),
                                   max_instructions=10000)
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(result['return_value'], 0)
        self.assertEqual(calls, [(17, 33, 36, 36, 48, 0xfe000000, 0, 0)])
        self.assertEqual(self.harness.read(0x0180de48, 1), b'\x01')
        self.assertEqual(self.harness.read(0x0180de4a, 6), b'A\xe1B\xe1\0\0')

    def test_mode0_native_text_queue_accepts_usb_menu_labels_and_32_bytes(self):
        # The queue and mode-0 encoder execute from stock XT1 bytes. Stub only
        # the downstream object creator so this checks queued code units and
        # capacity, not rasterization or visible menu integration.
        labels = (
            (b'DEVTOOLS', (0xe144, 0xe145, 0xe156, 0xe154,
                           0xe14f, 0xe14f, 0xe14c, 0xe153)),
            (b'USB DEBUGGING', (0xe155, 0xe153, 0xe142, 0xe120,
                                0xe144, 0xe145, 0xe142, 0xe155,
                                0xe147, 0xe147, 0xe149, 0xe14e, 0xe147)),
            (b'OFF', (0xe14f, 0xe146, 0xe146)),
            (b'ON', (0xe14f, 0xe14e)),
        )
        self.harness.write(0x0180eb3c, struct.pack('<HH', 17, 33))
        creator_calls = []
        self.harness.stub(0x01a54108,
            lambda caller: creator_calls.append(tuple(caller.arg(i) for i in range(8))) or 0,
            label='capture native resource creation after stock text queue')

        for text_bytes, expected_units in labels:
            with self.subTest(label=text_bytes.decode('ascii')):
                self.harness.write(0x0180de48, b'\0')
                self.harness.write(0x0180de4a, bytes(66))
                text = self.harness.alloc(len(text_bytes) + 1, data=text_bytes + b'\0')
                result = self.harness.call(
                    0x01a54b08, (text, 0, 0xffff, 0xffff, 0xffff),
                    max_instructions=10000,
                )
                self.assertTrue(result['returned'], result)
                self.assertIsNone(result['failure'], result)
                self.assertEqual(result['return_value'], 0)
                self.assertEqual(self.harness.read(0x0180de48, 1), b'\x01')
                queued = struct.unpack('<33H', self.harness.read(0x0180de4a, 66))
                self.assertEqual(queued[:len(expected_units)], expected_units)
                self.assertEqual(queued[len(expected_units)], 0)

        self.assertEqual(creator_calls, [(17, 33, 36, 36, 48, 0xfe000000, 0, 0)] * 4)

        # Mode 0 stores at most 32 glyph units plus the NUL word in a 66-byte
        # queue slot. A 33-byte input fails before queueing or creating an item.
        self.harness.write(0x0180de48, b'\0')
        self.harness.write(0x0180de4a, bytes(66))
        text32 = self.harness.alloc(33, data=b'A' * 32 + b'\0')
        result = self.harness.call(
            0x01a54b08, (text32, 0, 0xffff, 0xffff, 0xffff), max_instructions=10000,
        )
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(result['return_value'], 0)
        self.assertEqual(self.harness.read(0x0180de48, 1), b'\x01')
        self.assertEqual(struct.unpack('<33H', self.harness.read(0x0180de4a, 66)),
                         (0xe141,) * 32 + (0,))
        self.assertEqual(len(creator_calls), 5)

        self.harness.write(0x0180de48, b'\0')
        self.harness.write(0x0180de4a, bytes(66))
        text33 = self.harness.alloc(34, data=b'A' * 33 + b'\0')
        result = self.harness.call(
            0x01a54b08, (text33, 0, 0xffff, 0xffff, 0xffff), max_instructions=10000,
        )
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(result['return_value'], 0xffffffff)
        self.assertEqual(self.harness.read(0x0180de48, 1), b'\0')
        self.assertEqual(self.harness.read(0x0180de4a, 66), bytes(66))
        self.assertEqual(len(creator_calls), 5)

    def test_xt1_text_wrapper_saves_coordinates_queues_mode0_and_restores_state(self):
        # 0x01976180 is the native wrapper: it saves the 0x4c-byte drawing
        # state, sets x/y, queues mode-0 text, then restores the saved state.
        # Stub only the final object creator to observe queue arguments and the
        # temporary state; this does not exercise rasterization or display.
        initial_state = bytearray(b'\xa5' * 0x4c)
        struct.pack_into('<HH', initial_state, 0, 11, 22)
        # Zero the stock width/height/advance selectors so FFFF arguments use
        # the queue's verified native defaults.
        struct.pack_into('<HHH', initial_state, 0x24, 0, 0, 0)
        initial_state = bytes(initial_state)
        self.harness.write(0x0180eb3c, initial_state)
        self.harness.write(0x0180de48, b'\0')
        self.harness.write(0x0180de4a, bytes(66))
        text_bytes = b'USB DEBUGGING'
        text = self.harness.alloc(len(text_bytes) + 1, data=text_bytes + b'\0')
        creator_calls = []

        def observe_creator(caller):
            args = tuple(caller.arg(index) for index in range(8))
            creator_calls.append((args, caller.read(0x0180eb3c, 0x4c)))
            return 0

        self.harness.stub(0x01a54108, observe_creator,
                          label='observe native text wrapper queue output')
        result = self.harness.call(
            0x01976180, (text, 17, 33, 0xffff, 0xffff, 0xffff),
            max_instructions=20000,
        )
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(self.harness.read(0x0180eb3c, 0x4c), initial_state)
        self.assertEqual(self.harness.read(0x0180eff8, 0x4c), initial_state)
        self.assertEqual(self.harness.read(0x0180de48, 1), b'\x01')
        queued = struct.unpack('<33H', self.harness.read(0x0180de4a, 66))
        self.assertEqual(queued[:13],
                         (0xe155, 0xe153, 0xe142, 0xe120, 0xe144, 0xe145, 0xe142,
                          0xe155, 0xe147, 0xe147, 0xe149, 0xe14e, 0xe147))
        self.assertEqual(queued[13], 0)

        during_state = bytearray(initial_state)
        struct.pack_into('<HH', during_state, 0, 17, 33)
        self.assertEqual(creator_calls, [
            ((17, 33, 36, 36, 48, 0xfe000000, 0, 0), bytes(during_state))
        ])

    def test_fn_scene_alias_keeps_scene_number_in_both_contexts(self):
        # Before indexing the dispatch table, 0x01972a14 calls this alias
        # resolver. Its separate palette-reset boundary is not needed here.
        resets = []
        self.harness.stub(0x01975548, lambda caller: resets.append(caller.arg(0)) or 0,
                          label='capture scene alias palette reset')
        for context in (0, 0xcd):
            with self.subTest(context=context):
                result = self.harness.call(0x019ecd38, (314, context), max_instructions=1000)
                self.assertTrue(result['returned'], result)
                self.assertIsNone(result['failure'], result)
                self.assertEqual(result['return_value'], 314)
        self.assertEqual(resets, [0, 0])


if __name__ == '__main__':
    unittest.main()
