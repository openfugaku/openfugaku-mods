"""ARM sink routing and ownership; native encoding/storage are explicit boundaries.

These checks do not simulate sensor acquisition or assert native burst pacing.
"""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.stock.inventory import StockInventory


class SinkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = Path(__file__).resolve().parent
        cls.build = modtest.runtime(directory / 'fixture')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        cls.stock = StockInventory('x70-110').symbols

    def setUp(self):
        self.fixture = NativeFixture(self.build)
        self.h = self.fixture.h
        self.native = []
        self.resize_result = 1
        self.writer_status = 0
        self.publish_result = 1
        self.publish_status = 0
        self.configuration = {'sink_decision': 0, 'sink_reenter': 0}
        for name, count, output_arg, result in (
            ('record_prepare_capture_compression', 7, 5, 1),
            ('record_prepare_direct_capture_compression', 5, 4, 1),
            ('record_process_capture_dimensions', 4, 3, 0),
            ('record_publish_capture_file_bank', 3, 2, 1),
            ('record_prepare_capture_planes', 5, None, 1),
        ):
            def boundary(cpu, name=name, count=count, output_arg=output_arg, result=result):
                self.native.append((name, tuple(cpu.arg(i) for i in range(count))))
                if name == 'record_prepare_capture_planes':
                    if self.resize_result == 1:
                        words = list(struct.unpack('<7I', self.h.read(cpu.arg(1), 28)))
                        words[1] = 0x48000000
                        self.h.write(cpu.arg(2), struct.pack('<7I', *words))
                    return self.resize_result
                output = cpu.arg(output_arg)
                if output:
                    value = (self.writer_status if name == 'record_process_capture_dimensions' else
                             self.publish_status if name == 'record_publish_capture_file_bank' else 88)
                    self.h.write(output, struct.pack('<i', value))
                return self.publish_result if name == 'record_publish_capture_file_bank' else result
            self.h.stub(self.stock[name], boundary,
                        label='Declared native encoder/storage completion boundary: ' + name)
        self.stage = self.h.alloc(64)
        self.image = self.h.alloc(28)
        self.request = self.h.alloc(12)
        self.output = self.h.alloc(4)
        self.h.write(self.image, struct.pack('<7I', 0, 0x44000000, 320, 40, 32, 8, 0))
        self.h.write(self.request, struct.pack('<3I', 0, 0, 0))
        self.set_output(77)

    def tearDown(self):
        self.h.board.close()

    def call(self, name, *args):
        if name == 'x70_record_frame_sink_status':
            name = 'sink_fixture_status'
        result = self.fixture.call(self.symbols[name], args)
        return result if result < 0x80000000 else result - 0x100000000

    def get(self, name):
        value = self.fixture.get(self.symbols[name])
        return value if value < 0x80000000 else value - 0x100000000

    def put(self, name, value):
        self.configuration[name] = value
        self.call('sink_fixture_configure', self.configuration['sink_decision'] & 0xffffffff,
                  self.configuration['sink_reenter'])

    def set_output(self, value):
        self.h.write(self.output, struct.pack('<I', value))

    def compress(self, direct=False, stage=None):
        stage = self.stage if stage is None else stage
        if direct:
            return self.call('x70_frame_sink_compress_direct', stage, self.request,
                             self.image, 0x5678, self.output)
        return self.call('x70_frame_sink_compress', stage, self.image, 1,
                         self.request, 0x5678, self.output, 1)

    def publish(self, stage=None, mode=0):
        return self.call('x70_frame_sink_publish', self.stage if stage is None else stage,
                         mode, self.output)

    def begin_saved_stage(self, stage=None):
        stage = self.stage if stage is None else stage
        output_plane = self.h.alloc(28)
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        args = (stage, self.image, output_plane, 0, 1)
        self.assertEqual(self.call('x70_frame_sink_prepare', *args), 1)
        original_callback = self.call('sink_fixture_callback_request')
        request = self.h.alloc(8)
        output = self.h.alloc(4)
        self.h.write(request, struct.pack('<ii', 1, original_callback))
        return stage, original_callback, request, output

    def store_request(self, stage, request, output):
        self.call('x70_frame_sink_store', stage, 0, request, output)
        self.assertEqual(self.native[-1][0], 'record_process_capture_dimensions')
        writer_request = self.native[-1][1][2]
        operation, proxy = struct.unpack('<II', self.h.read(writer_request, 8))
        self.assertEqual(operation, 1)
        self.assertNotEqual(proxy, request)
        proxy_operation, callback = struct.unpack('<II', self.h.read(proxy, 8))
        self.assertEqual(proxy_operation, 0x7654)
        self.assertNotEqual(callback, 0)
        return proxy

    def dispatch_proxy(self, proxy, mode, argument):
        self.call('sink_fixture_dispatch_callback', proxy, mode, argument)

    def test_inactive_hooks_preserve_native_arguments_and_results(self):
        self.assertEqual(self.compress(), 1)
        self.assertEqual(self.native[-1], ('record_prepare_capture_compression',
            (self.stage, self.image, 1, self.request, 0x5678, self.output, 1)))
        self.assertEqual(self.compress(True), 1)
        self.assertEqual(self.native[-1], ('record_prepare_direct_capture_compression',
            (self.stage, self.request, self.image, 0x5678, self.output)))
        self.call('x70_frame_sink_store', self.stage, 2, self.request, self.output)
        self.assertEqual(self.native[-1], ('record_process_capture_dimensions',
            (self.stage, 2, self.request, self.output)))
        self.assertEqual(self.publish(mode=2), 1)
        self.assertEqual(self.get('sink_calls'), 0)

    def test_native_capture_release_retires_discard_without_storage(self):
        releases = []
        result = [1]
        self.h.stub(self.stock['record_current_capture'], lambda cpu: self.stage,
                    label='Native capture lookup boundary')
        def release(cpu):
            releases.append(cpu.arg(0))
            return result[0]
        self.h.stub(self.stock['record_current_release_frame'], release,
                    label='Native capture terminal release boundary')
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.put('sink_decision', 1)
        self.assertEqual(self.compress(), 1)
        self.assertEqual(self.call('x70_frame_sink_release_frame', 7), 1)
        self.assertEqual(self.call('sink_fixture_pending'), 1)
        self.assertEqual(self.call('sink_fixture_end'), -16)
        result[0] = 0
        self.assertEqual(self.call('x70_frame_sink_release_frame', 7), 0)
        self.assertEqual(releases, [7, 7])
        self.assertEqual(self.call('sink_fixture_pending'), 0)
        self.assertEqual(self.call('sink_fixture_end'), 0)

    def test_async_save_keeps_proxy_and_region_until_terminal_callback_returns(self):
        stage, original, request, output = self.begin_saved_stage()
        proxy = self.store_request(stage, request, output)
        self.assertEqual(self.call('sink_fixture_pending'), 2)
        self.assertEqual(self.call('sink_fixture_end'), -16)
        for mode, argument in ((0, 9), (1, 12)):
            self.dispatch_proxy(proxy, mode, argument)
            self.assertEqual(self.call('sink_fixture_pending'), 2)
            self.assertEqual(self.call('sink_fixture_end'), -16)
        self.put('sink_reenter', 1)
        self.dispatch_proxy(proxy, 2, 0)
        self.assertEqual(self.get('sink_end_inside'), -16)
        self.assertEqual(self.call('sink_fixture_callback_state', 0), 3)
        for index, (mode, argument) in enumerate(((0, 9), (1, 12), (2, 0))):
            self.assertEqual(self.call('sink_fixture_callback_state', 1 + 3 * index), original)
            self.assertEqual(self.call('sink_fixture_callback_state', 2 + 3 * index), mode)
            self.assertEqual(self.call('sink_fixture_callback_state', 3 + 3 * index), argument)
        self.assertEqual(self.call('sink_fixture_saved', 0), 1)
        self.assertEqual(self.call('sink_fixture_saved', 1), 1)
        self.assertEqual(self.call('sink_fixture_pending'), 0)
        self.assertEqual(self.call('sink_fixture_end'), 0)

    def test_async_terminal_and_writer_status_errors_are_sticky_without_forced_release(self):
        stage, _, request, output = self.begin_saved_stage()
        proxy = self.store_request(stage, request, output)
        self.dispatch_proxy(proxy, 2, -77)
        self.assertEqual(self.call('x70_record_frame_sink_status'), -77)
        self.assertEqual(self.call('sink_fixture_end'), -16)
        self.assertEqual(self.publish(stage=stage), 1)
        self.assertEqual(self.call('sink_fixture_end'), 0)

        stage = self.h.alloc(64)
        stage, _, request, output = self.begin_saved_stage(stage)
        self.writer_status = 5
        proxy = self.store_request(stage, request, output)
        self.assertEqual(self.call('x70_record_frame_sink_status'), -5)
        self.assertEqual(self.call('sink_fixture_end'), -16)
        self.dispatch_proxy(proxy, 2, 0)
        self.assertEqual(self.call('sink_fixture_end'), 0)
        self.assertEqual(self.call('sink_fixture_saved', 0), 0)

    def test_native_release_cannot_retire_async_writer_before_its_terminal_phase(self):
        stage, _, request, output = self.begin_saved_stage()
        proxy = self.store_request(stage, request, output)
        self.h.stub(self.stock['record_current_capture'], lambda cpu: stage,
                    label='Native capture lookup before async file completion')
        self.h.stub(self.stock['record_current_release_frame'], lambda cpu: 0,
                    label='Native capture release before async file completion')
        self.assertEqual(self.call('x70_frame_sink_release_frame', 7), 0)
        self.assertEqual(self.call('sink_fixture_pending'), 2)
        self.dispatch_proxy(proxy, 2, 0)
        self.assertEqual(self.call('sink_fixture_pending'), 0)
        self.assertEqual(self.call('sink_fixture_saved', 0), 1)
        self.assertEqual(self.call('sink_fixture_end'), 0)

    def test_consumed_async_storage_completes_original_no_file_callback_phases(self):
        operation=self.h.alloc(8)
        self.h.write(operation,struct.pack('<2I',1,self.symbols['sink_fixture_operation']))
        self.h.write(self.request,struct.pack('<3I',1,operation,0))
        self.assertEqual(self.call('sink_fixture_begin'),0)
        self.put('sink_decision',1)
        self.assertEqual(self.compress(),1)
        self.call('x70_frame_sink_store',self.stage,0,self.request,self.output)
        self.assertEqual(self.get('sink_operation_calls'),2)
        events=struct.unpack('<6I',self.h.read(self.symbols['sink_operation_events'],24))
        self.assertEqual(events,(operation,1,0,operation,2,0))
        self.assertEqual(self.fixture.get(self.output),0)
        self.assertEqual(self.call('sink_fixture_pending'),0)
        self.assertEqual(self.call('sink_fixture_status'),0)
        self.assertFalse(self.native)

    def test_published_carrier_sequence_requires_successful_stock_storage(self):
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.put('sink_decision', 1)
        self.assertEqual(self.compress(), 1)
        self.assertEqual(self.publish(), 1)
        self.assertEqual(self.call('sink_fixture_saved', 0), 0)
        self.assertEqual(self.call('sink_fixture_saved', 1), 0)

        self.put('sink_decision', 0)
        self.assertEqual(self.compress(), 1)
        self.assertEqual(self.publish(), 1)
        self.assertEqual(self.call('sink_fixture_saved', 0), 2)
        self.assertEqual(self.call('sink_fixture_saved', 1), 1)
        self.assertEqual(self.call('x70_record_frame_sink_status'), 0)

    def test_failed_storage_publication_is_not_a_saved_carrier(self):
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.assertEqual(self.compress(), 1)
        self.writer_status = 0
        # The existing boundary stub returns success for publication. Inject a
        # nonzero native phase result to model stock's failed-file branch.
        self.publish_result, self.publish_status = 0, 2
        self.assertEqual(self.publish(), 0)
        self.assertEqual(self.call('sink_fixture_saved', 0), 0)
        self.assertEqual(self.call('sink_fixture_saved', 1), 0)

    def test_failure_drain_still_completes_original_operation_callbacks(self):
        operation = self.h.alloc(8)
        self.h.write(operation, struct.pack('<2I', 1, self.symbols['sink_fixture_operation']))
        self.h.write(self.request, struct.pack('<3I', 1, operation, 0))
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.put('sink_decision', -61)
        self.assertEqual(self.compress(), 0)
        self.call('x70_frame_sink_store', self.stage, 0, self.request, self.output)
        self.assertEqual(self.get('sink_operation_calls'), 2)
        events = struct.unpack('<6I', self.h.read(self.symbols['sink_operation_events'], 24))
        self.assertEqual(events, (operation, 1, 0, operation, 2, 0))
        self.assertEqual(self.call('x70_record_frame_sink_status'), -61)

    def test_consumer_sees_borrowed_input_and_reentrant_end_retains_owner(self):
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.assertEqual(self.call('sink_fixture_begin'), -16)
        self.put('sink_reenter', 1)
        self.put('sink_decision', 1)
        self.assertEqual(self.compress(True), 1)
        args = struct.unpack('<7I', self.h.read(self.symbols['sink_arguments'], 28))
        self.assertEqual(args, (0x1234, self.stage, self.image, 0, 0, 1, 0x44000000))
        self.assertEqual(self.get('sink_end_inside'), -16)
        self.assertEqual(self.fixture.get(self.output), 0)
        self.assertFalse(self.native)
        self.assertEqual(self.call('sink_fixture_pending'), 1)
        self.assertEqual(self.call('sink_fixture_end'), -16)
        self.assertEqual(self.publish(), 1)
        self.assertEqual(self.call('sink_fixture_pending'), 0)
        self.assertFalse(self.native)
        self.assertEqual(self.call('sink_fixture_end'), 0)

    def test_consumed_frames_recycle_stage_decisions_and_only_final_frame_saves(self):
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.put('sink_decision', 1)
        for index in range(64):
            stage = self.h.alloc(64)
            self.assertEqual(self.compress(index % 2 == 0, stage), 1)
            if index % 2:
                self.call('x70_frame_sink_store', stage, int(index % 3 == 0), self.request, self.output)
            else:
                self.assertEqual(self.publish(stage, mode=int(index % 3 == 0)), 1)
            self.assertEqual(self.fixture.get(self.output), 0)
        self.assertFalse(self.native)
        self.put('sink_decision', 0)
        self.assertEqual(self.compress(), 1)
        self.assertEqual(self.publish(), 1)
        self.assertEqual([entry[0] for entry in self.native],
                         ['record_prepare_capture_compression', 'record_publish_capture_file_bank'])
        self.assertEqual(self.call('x70_record_frame_sink_status'), 0)
        self.assertEqual(self.call('sink_fixture_end'), 0)

    def test_failure_is_sticky_and_no_stage_is_written_after_failure(self):
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.put('sink_decision', -61)
        self.assertEqual(self.compress(), 0)
        self.assertEqual(self.call('x70_record_frame_sink_status'), -61)
        self.put('sink_decision', 0)
        self.assertEqual(self.compress(True), 0)
        self.assertEqual(self.publish(), 1)
        self.assertFalse(self.native)
        self.assertEqual(self.call('sink_fixture_end'), 0)
        self.assertEqual(self.compress(), 1)
        self.assertEqual(len(self.native), 1)

    def test_unobserved_storage_and_additional_file_graph_fail_closed(self):
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.assertEqual(self.publish(), 1)
        self.assertEqual(self.call('x70_record_frame_sink_status'), -5)
        self.assertFalse(self.native)
        self.assertEqual(self.call('sink_fixture_end'), 0)
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.assertEqual(self.compress(), 1)
        self.native.clear()
        self.assertEqual(self.publish(mode=2), 1)
        self.assertEqual(self.call('x70_record_frame_sink_status'), -95)
        self.assertFalse(self.native)

    def test_developed_notification_precedes_derivatives_and_encoding(self):
        output_plane = self.h.alloc(28)
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.put('sink_decision', 1)
        args = (self.stage, self.image, output_plane, 0, 1)
        self.assertEqual(self.call('x70_frame_sink_prepare', *args), 1)
        self.assertEqual(self.native, [('record_prepare_capture_planes', args)])
        event = struct.unpack('<12I', self.h.read(self.symbols['sink_events'], 48))
        self.assertEqual((event[2], event[6], event[10], event[11]), (self.image, 0x44000000, 1, 1))
        self.assertEqual(self.compress(), 1)
        event = struct.unpack('<12I', self.h.read(self.symbols['sink_events'] + 48, 48))
        self.assertEqual((event[10], event[11]), (1, 0))
        self.assertEqual(len(self.native), 1, 'Consumed encoding must not call stock JPEG')

    def test_native_derivative_failure_is_not_reported_as_success(self):
        output_plane = self.h.alloc(28)
        self.assertEqual(self.call('sink_fixture_begin'), 0)
        self.resize_result = 0
        self.assertEqual(self.call('x70_frame_sink_prepare', self.stage, self.image,
            output_plane, 0, 1), 0)
        self.assertEqual(self.get('sink_calls'), 1)


if __name__ == '__main__':
    unittest.main()
