"""Regression for the font-raster camera losses at 03:43/14:17 UTC 2026-10-27.

Those receipts contain INSTALL/INIT, then a lost EXE_M release, no rollback.
UILIB priority 9 outranks the ff80 task's priority 11. Test the shared continuation
scheduling boundary separately from the actual stock zero-tick no-op. The
queue and positive-delay boundaries below are explicit callee substitutions;
the USB lifecycle CLI is the separate scheduler/transport qualification.
"""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness


class PostedSchedulingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/post-probe')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110', sections=('kernel0', 'section4', 'section5'), ram_fixture=(),
            payloads=tuple((int(r['address'], 16), (self.build / r['file']).read_bytes())
                           for r in self.manifest['regions']))
        self.addCleanup(self.h.board.close)
        self.events = []
        self.task = 0x21
        self.send_result = 0

        def send(ctx):
            self.events.append(('send', ctx.arg(0), ctx.arg(1)))
            return self.send_result

        self.h.stub(0x8faf8c, send, label='Declared UI event queue admission')
        self.h.stub(0x9c19e0, lambda ctx: self.task, label='Declared producer task (0 means ISR)')
        self.h.stub(0x9c1a10, lambda ctx: self.events.append(('sleep', ctx.arg(0))) or 0,
                    label='Positive-delay scheduling boundary; stock zero path tested separately')
        self.call('menu_input_boot')

    def call(self, name, *args):
        result = self.h.call(self.symbols[name], args, max_instructions=100_000)
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'])
        return result['return_value']

    def test_uilib_continuation_sleeps_after_publication_and_consumes_exactly_once(self):
        self.assertEqual(self.call('probe_post'), 0)
        send, sleep = self.events
        self.assertEqual(sleep, ('sleep', 1))
        self.assertEqual(self.call('x70_menu_internal_posted', *send[1:]), 1)
        self.assertEqual(self.call('x70_menu_internal_posted', *send[1:]), 1)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_calls'], 4), 'little'), 1)

    def test_uilib_one_shot_does_not_sleep_and_consumes_exactly_once(self):
        self.assertEqual(self.call('probe_post_once'), 0)
        send, = self.events
        self.assertEqual(send[0], 'send')
        self.assertEqual(self.call('x70_menu_internal_posted', *send[1:]), 1)
        self.assertEqual(self.call('x70_menu_internal_posted', *send[1:]), 1)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_calls'], 4), 'little'), 1)

    def test_each_uilib_continuation_yields_even_when_slots_are_reused(self):
        for count in range(1, 33):
            self.events.clear()
            self.assertEqual(self.call('probe_post'), 0)
            send, sleep = self.events
            self.assertEqual(sleep, ('sleep', 1))
            self.assertEqual(self.call('x70_menu_internal_posted', *send[1:]), 1)
            self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_calls'], 4), 'little'), count)

    def test_isr_and_other_task_producers_do_not_sleep(self):
        for task in (0, 1, 0x24):
            self.task = task
            self.assertEqual(self.call('probe_post'), 0)
        self.assertTrue(all(event[0] == 'send' for event in self.events))

    def test_failed_send_and_full_queue_do_not_sleep(self):
        self.send_result = 1
        self.assertEqual(self.call('probe_post'), 0xfffffffb)
        self.assertEqual(len(self.events), 1)
        self.send_result = 0
        for _ in range(16):
            self.assertEqual(self.call('probe_post'), 0)
        before = len(self.events)
        self.assertEqual(self.call('probe_post'), 0xfffffff0)
        self.assertEqual(len(self.events), before)

    def packet(self, code, argument=0):
        return self.h.alloc(88, data=struct.pack('<IIHHI', code, argument, 0, 0, 0)+bytes(72))

    def test_install_catches_a_receive_already_inside_the_stock_reader(self):
        self.assertEqual(self.call('probe_post_once'), 0)
        _, code, argument = self.events[0]
        packet = self.packet(code, argument)
        self.assertEqual(self.call('x70_menu_after_native_read', packet, 0), 1)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_calls'], 4), 'little'), 1)

    def test_early_post_waits_for_menu_input_boot(self):
        # A post made before menu input boots (FM_BootScreenOn) is held back:
        # stock must not take its packet, and the callback runs once
        # menu_input_boot sends it again.
        self.h.replace_payload(self.symbols['menu_process_packet'], bytes(4),
                               reason='Exercise packet handling before menu input boot')
        self.assertEqual(self.call('probe_post_once'), 0)
        _, code, argument = self.events[0]
        self.assertEqual(self.call('x70_menu_after_native_read', self.packet(code, argument), 0), 1)
        self.assertEqual(self.call('x70_menu_after_native_read', self.packet(8), 0), 0)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_calls'], 4), 'little'), 0)
        self.call('menu_input_boot')
        self.assertEqual(self.events[-1], ('send', code, argument))
        self.assertEqual(self.call('x70_menu_after_native_read', self.packet(code, argument), 0), 1)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_calls'], 4), 'little'), 1)
        sent = len(self.events)
        self.call('menu_input_boot')
        self.assertEqual(len(self.events), sent)

    def test_wrapped_receive_and_return_splice_filter_each_packet_once(self):
        self.h.stub(0x103c528, 0, label='Declared successful stock queue receive; packet already supplied')
        self.assertEqual(self.call('probe_track_keys'), 0)
        packet = self.packet(8)
        result = self.call('x70_menu_read_event', packet)
        self.assertEqual(result, 0)
        self.assertEqual(self.call('x70_menu_after_native_read', packet, result), 0)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_key_calls'], 4), 'little'), 1)

    def test_read_already_blocked_when_overlay_boot_completes(self):
        self.h.replace_payload(self.symbols['menu_process_packet'], bytes(4),
                               reason='Exercise a receive waiting during overlay boot')
        def finish_boot(ctx):
            ctx.write(self.symbols['menu_process_packet'],
                      struct.pack('<I', self.symbols['process_read_event']))
            return 0
        self.h.stub(0x103c528, finish_boot, label='Overlay boot completes during stock packet receive')
        self.assertEqual(self.call('probe_track_keys'), 0)
        packet = self.packet(8)
        self.assertEqual(self.call('x70_menu_read_event', packet), 0)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_key_calls'], 4), 'little'), 1)

    def check_return(self, name, continuation, code, native_result, expected):
        packet = self.packet(code)
        self.h.stop_at(continuation)
        saved = {'r1': 0x11223344, 'r2': 0x22334455, 'r3': 0x33445566, 'r12': 0x44556677,
                 'r4': packet, 'r5': 0}
        result = self.h.call(self.symbols[name], (native_result,), registers=saved, max_instructions=100_000)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(result['registers']['pc'], continuation)
        self.assertEqual(result['registers']['r0'], expected)
        flags = (expected & 0x80000000) | (0x40000000 if expected == 0 else 0) | 0x20000000
        self.assertEqual(result['registers']['cpsr'] & 0xf0000000, flags)
        for register, value in saved.items():
            self.assertEqual(result['registers'][register], value)
        return result

    def test_first_return_splice_preserves_native_registers_and_zero_result(self):
        self.check_return('x70_menu_read_return_a', 0xf87b04, 8, 0, 0)

    def test_second_return_splice_preserves_native_registers_and_error(self):
        self.check_return('x70_menu_read_return_b', 0xf87c48, 8, 0xfffffffb, 0xfffffffb)



class StockZeroDelayTests(unittest.TestCase):
    def test_zero_tick_reports_success_after_interrupt_only_rotate_refuses(self):
        # Stock table is initialized by 0x40430: +0x11c -> 0x4c5f8,
        # +0x1618 -> 0x412c0. Seed that exact interface subset as caller RAM.
        table = bytearray(0x162c)
        struct.pack_into('<I', table, 0x11c, 0x4c5f8)
        struct.pack_into('<I', table, 0x1618, 0x412c0)
        h = FirmwareHarness(firmware='x70-110', sections=('kernel0', 'section4'),
            ram_fixture=((0x60880, bytes(table)), (0xcc74c0, struct.pack('<I', 0x60880))))
        self.addCleanup(h.board.close)
        h.write(0xfff0030c, bytes(4))  # ordinary task, not interrupt context
        returned = []
        h.observe(0x4c618, lambda ctx: returned.append(ctx.arg(0)),
                  label='Observe stock interrupt-only rotation return')
        result = h.call(0x9c1a10, (0,), max_instructions=1000, coverage=True)
        self.assertTrue(result['returned'], result)
        self.assertEqual(result['return_value'], 0)
        self.assertEqual(returned, [0xffffffe7])  # ignored -25
        self.assertNotIn(0x43760, result['executed'])  # no scheduler entry
        self.assertNotIn(0x46f10, result['executed'])  # no positive task delay

    def test_positive_tick_removes_uilib_and_selects_ready_usb_task(self):
        table = bytearray(0x162c)
        struct.pack_into('<I', table, 0x4c, 0x46f10)
        struct.pack_into('<I', table, 0x1618, 0x412c0)
        h = FirmwareHarness(firmware='x70-110', sections=('kernel0', 'section4'),
            ram_fixture=((0x60880, bytes(table)), (0xcc74c0, struct.pack('<I', 0x60880))))
        self.addCleanup(h.board.close)

        def words(address, *values):
            h.write(address, struct.pack('<' + 'I' * len(values), *values))

        context = h.alloc(0x84, data=bytes(0x84))
        ready = h.alloc(16 * 8, data=bytes(16 * 8))
        bitmap = h.alloc(4, data=struct.pack('<I', (1 << 8) | (1 << 10)))
        top = h.alloc(4, data=bytes(4))
        unknown = h.alloc(4, data=bytes(4))
        tick = h.alloc(4, data=struct.pack('<I', 100))
        config = h.alloc(0x28, data=bytes(0x28))
        uilib = h.alloc(0x38, data=bytes(0x38))
        usb = h.alloc(0x38, data=bytes(0x38))
        words(config + 0x20, 0x21)
        words(uilib, ready + 8 * 8, ready + 8 * 8, config, 1 | (8 << 8))
        words(usb, ready + 10 * 8, ready + 10 * 8, config, 1 | (10 << 8))
        for priority in range(16):
            task = uilib if priority == 8 else usb if priority == 10 else ready + priority * 8
            words(ready + priority * 8, task, task)
        words(top, uilib)
        words(context + 0x0c, 0x43af8, 0x43b34)  # lock acquire/release
        words(context + 0x20, ready, bitmap, 0xfff0042c, top, unknown)
        words(context + 0x40, tick)
        words(0xfff0031c, context)
        words(0xfff0042c, uilib)
        words(0xfff00434, 1)
        words(0xfff0030c, 0)
        timers = []
        h.stub(0x43af8, 0, label='Uncontended kernel scheduler lock')
        h.stub(0x43b34, 0, label='Kernel scheduler unlock')
        h.stub(0x44d3c, lambda ctx: timers.append(ctx.arg(2)) or 0,
               label='Observe timer insertion deadline; no timer hardware modeled')
        h.stop_at(0x43760)  # inspect actual ready-list changes before context switch
        result = h.call(0x9c1a10, (1,), registers={'cpsr': 0x13},
                        max_instructions=10_000, coverage=True)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(result['registers']['pc'], 0x43760)
        self.assertEqual(timers, [101])
        self.assertEqual(h.read(uilib + 0xc, 1), b'\x02')  # asleep
        self.assertEqual(h.read(usb + 0xc, 1), b'\x01')  # ready
        self.assertEqual(int.from_bytes(h.read(top, 4), 'little'), usb)


if __name__ == '__main__':
    unittest.main()
