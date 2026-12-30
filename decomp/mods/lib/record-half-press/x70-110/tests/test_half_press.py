"""Original UI sender and serializer with explicit task/queue boundaries and real lifetime ownership."""
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[6]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness


class HalfPressTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(Path(__file__).with_name('fixture'))
        cls.manifest = modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}
        site = next(w for w in cls.manifest['words'] if int(w['address'], 16) == 0x1044dbc)
        assert int(site['old'], 16) == 0xeb02625e, site

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110', sections=('section4', 'section5'), ram_fixture=(),
            payloads=[(int(r['address'], 16), (self.build / r['file']).read_bytes())
                      for r in self.manifest['regions']],
            patches=[(int(w['address'], 16), struct.pack('<I', int(w['new'], 16)))
                     for w in self.manifest['words'] if int(w['address'], 16) == 0x1044dbc],
            fetch_guard=True)
        self.enqueued, self.allocations = [], []
        self.enqueue_status = 0
        self.h.stub(0x1044bb0, 0x202, label='Explicit focus-display option boundary')
        def allocate(context):
            self.allocations.append(context.arg(0))
            return 0x20b0041
        self.h.stub(0x1067e24, allocate, label='Explicit native category-token allocation boundary')
        self.h.stub(0x9c19e0, 1, label='Explicit current UI task identity')
        self.h.stub(0x8fad48, 0, label='Native enqueue-error reporting boundary')
        def enqueue(context):
            packet = self.words(context.arg(1), 3)
            self.enqueued.append((context.arg(0), packet[:2], self.words(packet[2], 4)))
            return self.enqueue_status
        self.h.stub(0x9c2d64, enqueue, label='Observe original serialized CREC message; no recipient RTOS task')
        self.h.write(0xcbe8d0, struct.pack('<I', 0x13))

    def tearDown(self):
        self.h.board.close()

    def words(self, address, count):
        return list(struct.unpack('<' + 'I' * count, self.h.read(address, count * 4)))

    def call(self, name, *args):
        address = name if isinstance(name, int) else self.symbols[name]
        result = self.h.call(address, args, max_instructions=200000)
        self.assertTrue(result['returned'], result['failure'])
        self.assertIsNone(result['failure'])
        value = result['return_value']
        return value if value < 0x80000000 else value - 0x100000000

    def events(self):
        count = self.words(self.symbols['half_fixture_count'], 1)[0]
        raw = self.words(self.symbols['half_fixture_events'], count * 5) if count else []
        return [raw[i:i+5] for i in range(0, len(raw), 5)]

    def bind(self):
        self.assertEqual(self.call('half_fixture_register', 0), 0)
        self.call('x70_record_half_press_initialize')
        self.assertEqual(self.call('x70_record_half_press_ready'), 0)

    def test_original_sender_preserves_packet_and_allocates_only_its_native_token(self):
        self.bind()
        self.assertEqual(self.call(0x1044d74), 0)
        self.assertEqual(self.allocations, [0x20b0000])
        self.assertEqual(self.enqueued, [(3, [0x3010204, 16], [0xa0, 0x202, 0x13, 0x20b0041])])
        self.assertEqual(self.events(), [[1, 0x20b0041, 0, 0, 0]])
        self.assertEqual(self.words(0xcc2180, 1), [0])

    def test_enqueue_refusal_is_preserved_without_claiming_completion(self):
        self.bind()
        self.enqueue_status = -16
        self.assertEqual(self.call(0x1044d74), -16)
        self.assertEqual(self.events(), [[1, 0x20b0041, 0, 0, 0xfffffff0]])
        self.assertEqual(self.words(0xcc2180, 1), [0xfffffff0])

    def test_only_s1_category_completions_are_observed_and_previous_owner_is_chained(self):
        self.call('half_fixture_set_previous')
        self.bind()
        self.call('x70_record_half_press_initialize')
        for code, token, phase in ((0x816, 0x20d0041, 0), (0x83a, 0x20b0041, 0),
                                    (0x816, 0x20b0041, 0x80), (0x829, 0x20b0042, 0)):
            self.call('x70_record_half_press_input', code, token, phase)
        self.assertEqual(self.events(), [[2, 0x20b0041, 0x816, 0x80, 0],
                                         [2, 0x20b0042, 0x829, 0, 0]])
        self.assertEqual(self.words(self.symbols['half_fixture_prior'], 4), [4, 0x829, 0x20b0042, 0])
        self.assertEqual(self.words(self.symbols['x70_menu_input_observer'], 1),
                         [self.symbols['x70_record_half_press_input']])
        self.assertEqual(self.call('half_fixture_live'), 1)

    def test_failed_binding_leaves_previous_pointer_and_request_behavior_intact(self):
        self.assertEqual(self.call('half_fixture_teardown', 0), 0)
        self.call('x70_record_half_press_initialize')
        self.assertEqual(self.call('x70_record_half_press_ready'), -16)
        self.assertEqual(self.call('half_fixture_register', 0), 0)
        self.assertEqual(self.call(0x1044d74), 0)
        self.assertEqual(self.events(), [])
        self.assertEqual(self.words(self.symbols['x70_menu_input_observer'], 1), [0])

    def test_real_lifetime_restores_previous_observer_and_stops_new_observations(self):
        self.call('half_fixture_set_previous')
        self.bind()
        self.assertEqual(self.call('half_fixture_live'), 1)
        # Sender hook is still installed: report hooks_stock=0 truthfully.
        # No heap is owned; the real lifetime code retires its pointer store.
        self.assertEqual(self.call('half_fixture_teardown', 0), 0)
        self.assertEqual(self.call('half_fixture_live'), 0)
        self.assertEqual(self.words(self.symbols['x70_menu_input_observer'], 1),
                         [self.symbols['half_fixture_previous']])
        self.assertEqual(self.call('x70_record_half_press_ready'), -16)
        self.assertEqual(self.call(0x1044d74), 0)
        self.assertEqual(self.events(), [])

    def test_registry_is_bounded_idempotent_and_broadcasts_without_allocating(self):
        self.bind()
        for index in range(4):
            self.assertEqual(self.call('half_fixture_register', index), 0)
        self.assertEqual(self.call('half_fixture_register', 0), 0)
        self.assertEqual(self.call('half_fixture_register', 4), -28)
        self.assertEqual(self.call('half_fixture_register', 5), -22)
        self.call('x70_record_half_press_input', 0x816, 0x20b0001, 0)
        self.assertEqual(len(self.events()), 1)
        self.assertEqual(self.words(self.symbols['half_fixture_other'], 1), [3])
        self.assertEqual(self.allocations, [])


if __name__ == '__main__':
    unittest.main()
