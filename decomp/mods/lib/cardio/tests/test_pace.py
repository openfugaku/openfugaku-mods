"""Event-driven boot pacing, using the real A32 work and poll schedulers."""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest, sd_card
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness

RUNNING, STOPPED = 1, 2
DONE, POWER_OFF, TEARDOWN, REMOVED, LIMIT = 1, 2, 3, 4, 5
PACER = 16
PACE_STATUS_PERIODS, PACE_STATUS_ACTIVE = 12, 16


class BootPacing(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/pace_fixture')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        payloads = [(int(r['address'], 16), (self.build / r['file']).read_bytes()) for r in self.manifest['regions']]
        self.h = FirmwareHarness(firmware='x70-110', sections=('kernel0', 'kernel1', 'section4', 'section5'),
            payloads=payloads, ram_fixture=(), devices=(system_timers(),))
        self.now = 0
        self.timers = {}
        self.next_handle = 1
        self.timer_error = 0

        def timer_start(context):
            self.assertEqual(context.arg(0), 0x10f, "work uses one-shot timers")
            if self.timer_error:
                return self.timer_error
            handle = self.next_handle
            self.next_handle += 1
            callback = context.arg(2)
            delay = context.arg(1)
            self.timers[handle] = [self.now + delay, callback]
            context.write(context.arg(3), struct.pack('<I', handle))
            return 0

        def timer_stop(context):
            self.timers.pop(context.arg(0), None)
            return 0

        self.h.stub(self.symbols['ui_sys_start_timer'], timer_start, label='fake stock timer')
        self.h.stub(self.symbols['ui_sys_stop_timer'], timer_stop, label='fake stock timer cancel')

        self.h.stub(self.symbols['FM_TimerClock_milliseconds'], lambda _c: self.now & 0xffffffff,
                    label='fake event timer clock')
        self.h.stub(self.symbols['dispatch_elapsed_milliseconds'], lambda _c: self.now,
                    label='fake stock elapsed-millisecond clock')
        self.device = self.h.alloc(0x200)
        self.h.write(self.device + 0x114, struct.pack('<i', 1))
        self.poke(self.symbols['storage_context_slot'], self.device)
        addresses = struct.unpack('<5I', self.h.read(self.symbols['pace_fixture_addresses'], 20))
        self.mode, self.tokens = addresses[0], addresses[1]
        self.run_address, self.pacers = addresses[2], self.symbols['pace_fixture_pacers']
        self.stock_poll = self.symbols['stock_poll']
        self.control = self.h.alloc(36)
        self.call('pace_fixture_bind', self.control)
        # DriverHarness enters exported functions directly and does not run
        # boot events: wire the scheduler, initialize FM_POLL_DEFINE's private
        # work pointer, and let main-phase work run as FM_BootScreenOn does.
        self.call('FM_WorkWiring_register')
        self.call('fm_poll_init_stock_poll')
        self.assertEqual(self.call('FM_Work_prepare'), 1)
        self.call('FM_Work_phaseArrived', 2)
        self.call('pace_init')
        self.set_mode(3)
        sd_card.storage_opened(self.call, self.symbols)
        while self.timers:                      # work that follows the mount
            self.fire_next_timer()
        self.assertEqual(self.call('FM_Cardio_ready'), 1)

    def tearDown(self):
        self.h.board.close()

    def call(self, name, *args):
        result = self.h.call(self.symbols.get(name, name), args, max_instructions=200000)
        self.assertTrue(result['returned'], result['failure'])
        return result['return_value']

    def poke(self, address, value):
        self.call('pace_fixture_poke', address, value)

    def set_mode(self, mode):
        self.poke(self.mode, mode)

    def set_loading(self, values):
        self.h.write(self.control, struct.pack('<3i', *values))

    def set_starts(self, values):
        self.h.write(self.control + 24, struct.pack('<3i', *values))

    def ticks(self):
        return list(struct.unpack('<3i', self.h.read(self.control + 12, 12)))

    def status(self):
        return struct.unpack('<3i', self.h.read(self.symbols['FM_cardioPaceStatus'], 12))

    def counters(self):
        address = self.symbols['FM_cardioPaceStatus']
        return struct.unpack('<6I', self.h.read(address + PACE_STATUS_PERIODS, 24))

    def register(self, *order):
        for i in order:
            self.assertEqual(self.call('FM_CardioPace_register', self.pacers + PACER * i), 0)

    def fire_next_timer(self):
        self.assertTrue(self.timers, 'expected an armed work or poll timer')
        handle, (deadline, callback) = min(self.timers.items(), key=lambda item: item[1][0])
        self.timers.pop(handle)
        self.now = max(self.now, deadline)
        self.call(callback)

    def until(self, predicate, limit=100):
        while not predicate() and limit:
            self.fire_next_timer()
            limit -= 1
        self.assertTrue(predicate(), 'scheduled work did not reach its expected state')

    def run_work(self):
        self.until(lambda: bool(self.ticks()[0] or self.ticks()[1] or self.ticks()[2]) or self.status()[0] == STOPPED)

    def completed(self):
        self.call('pace_fixture_job_completed')

    def test_early_events_wait_for_main_phase_scheduler(self):
        schedule = self.symbols['pace_schedule_work']
        ready = self.h.read(schedule, 4)
        self.h.replace_payload(schedule, bytes(4), reason='Exercise event subscribers before main boot')
        self.poke(self.symbols['FM_cardioPaceStatus'], RUNNING)
        self.call('pace_fixture_mode_changed')
        self.completed()
        while self.timers:                      # other subscribers' work may run
            self.fire_next_timer()
        self.assertEqual(self.counters()[0], 0, 'the pump has not run')
        self.h.replace_payload(schedule, ready, reason='The pointer pace_init stored at main boot')
        self.call('pace_fixture_mode_changed')
        self.until(lambda: self.counters()[0])

    def test_registration_schedules_work_and_completion_event_advances_priority(self):
        self.set_loading([1, 1, 1])
        self.register(2, 0, 1, 0)
        self.assertTrue(self.timers, 'registration arms initial work and total deadline')
        self.set_starts([1, 1, 1])
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 0])
        self.assertEqual(self.call('FM_Cardio_busy'), 1)
        self.assertEqual(len(self.timers), 1, 'only bounded active-time work remains scheduled')
        self.call('pace_fixture_active', 0)
        self.completed()
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [2, 0, 0])

    def test_timer_start_failure_stops_the_pump(self):
        self.set_loading([1, 0, 0])
        self.timer_error = 7
        status = self.call('FM_CardioPace_register', self.pacers)
        self.assertNotEqual(status, 0)
        state, reason, start_error = self.status()
        self.assertEqual((state, reason), (STOPPED, 6))
        self.assertNotEqual(start_error, 0)
        self.assertEqual(self.ticks(), [0, 0, 0])

    def test_mode_event_wakes_work_and_non_rec_mode_does_not_step(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.set_mode(5)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 0])
        self.set_mode(3)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 0])

    def test_rec_transition_waits_for_idle_mode_event(self):
        self.set_loading([1, 0, 0])
        self.poke(self.symbols['record_transition_state'] + 0x30, 1)
        self.register(0)
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 0])
        self.poke(self.symbols['record_transition_state'] + 0x30, 0)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 0])

    def test_job_in_flight_waits_for_completion_event_without_polling(self):
        self.set_loading([0, 0, 1])
        self.register(2)
        self.set_starts([0, 0, 1])
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 1])
        # While the card request owns the queue, only the bounded timeout is armed.
        self.assertEqual(len(self.timers), 1)
        self.call('pace_fixture_active', 0)
        self.completed()
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 2], self.status())

    def test_stock_file_and_catalog_activity_use_bounded_quiet_poll(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.poke(self.tokens + 4 * 7, 0x1234)
        self.assertEqual(self.call('FM_Cardio_stockBusy'), 1)
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 0])
        self.assertTrue(self.timers, ('stock activity starts its bounded poll', self.status(), self.counters(),
                                     hex(struct.unpack('<I', self.h.read(self.stock_poll, 4))[0])))
        self.poke(self.tokens + 4 * 7, 0)
        for offset in (0x1f6, 0x1f7, 0x1f8):
            self.call('pace_fixture_poke_byte', self.device + offset, 1)
            self.fire_next_timer()
            self.assertEqual(self.ticks(), [0, 0, 0], 'each stock catalog flag gates loader work')
            self.call('pace_fixture_poke_byte', self.device + offset, 0)
        for _ in range(10):
            self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 0])
        self.poke(self.tokens + 4 * 7, 0x1234)
        self.fire_next_timer()
        self.poke(self.tokens + 4 * 7, 0)
        quiet_start = self.now
        self.until(lambda: self.ticks()[0] == 1, limit=50)
        self.assertGreaterEqual(self.now - quiet_start, 200)

    def test_stock_quiet_gate_survives_leaving_rec(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.poke(self.tokens, 0x1234)
        self.fire_next_timer()
        self.set_mode(5)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.poke(self.tokens, 0)
        self.set_mode(3)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 0])
        quiet_start = self.now
        self.until(lambda: self.ticks()[0] == 1, limit=50)
        self.assertGreaterEqual(self.now - quiet_start, 200)

    def test_completion_publishing_blocks_steps_until_publication_finishes(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.call('pace_fixture_publishing', 1)
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 0, 0])
        self.call('pace_fixture_publishing', 0)
        self.completed()
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 0])

    def test_priority_yields_after_a_tick_that_issues_no_request(self):
        self.set_loading([1, 0, 1])
        self.register(0, 2)
        self.set_starts([0, 0, 1])
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 0])
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 1])

    def test_parse_only_step_gets_one_bounded_follow_up(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 0])
        self.set_starts([1, 0, 0])
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [2, 0, 0])
        self.assertEqual(self.call('FM_Cardio_busy'), 1)

    def test_blocked_loader_does_not_reschedule_forever(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.fire_next_timer()
        self.fire_next_timer()
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [2, 0, 0])
        self.assertEqual(len(self.timers), 1, 'only the one-shot deadline remains')

    def test_no_card_stops_on_next_eligible_work_and_removal(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.fire_next_timer()
        self.assertEqual(self.status()[:2], (STOPPED, REMOVED))
        self.assertEqual(self.ticks(), [0, 0, 0])

    def test_no_sd_card_at_start_stops_at_active_deadline(self):
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.set_loading([1, 0, 0])
        self.register(0)
        self.fire_next_timer()
        self.assertEqual(self.status()[0], RUNNING)
        self.assertEqual(self.ticks(), [0, 0, 0])
        self.until(lambda: self.status()[0] == STOPPED)
        self.assertEqual(self.status()[:2], (STOPPED, LIMIT))
        self.assertGreaterEqual(self.now, 30000)

    def test_power_off_stops_and_cancels_pending_work(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.set_mode(0xe)
        self.fire_next_timer()
        self.assertEqual(self.status()[:2], (STOPPED, POWER_OFF))

    def test_completion_stops_when_every_loader_finishes(self):
        self.set_loading([1, 1, 0])
        self.register(0, 1)
        self.fire_next_timer()
        self.set_loading([0, 0, 0])
        self.completed()
        self.fire_next_timer()
        self.assertEqual(self.status()[:2], (STOPPED, DONE))

    def test_a_late_loader_restarts_a_done_pump(self):
        self.set_loading([0, 0, 0])
        self.register(0)
        self.fire_next_timer()
        self.assertEqual(self.status()[:2], (STOPPED, DONE))
        self.set_loading([0, 1, 0])
        self.register(1)
        self.assertEqual(self.status()[0], RUNNING)
        self.set_starts([0, 1, 0])
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [0, 1, 0])

    def test_total_deadline_stops_a_loader_waiting_outside_rec(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.set_mode(5)
        self.call('pace_fixture_mode_changed')
        self.until(lambda: self.status()[0] == STOPPED)
        self.assertEqual(self.status()[:2], (STOPPED, LIMIT))
        self.assertGreaterEqual(self.now, 60000)

    def test_active_rec_deadline_stops_after_thirty_seconds(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.set_starts([1, 0, 0])
        self.fire_next_timer()
        self.assertEqual(self.ticks(), [1, 0, 0])
        self.now += 30000
        self.fire_next_timer()  # active deadline wakes pace work
        self.fire_next_timer()  # pace work accounts elapsed REC time
        self.assertEqual(self.status()[:2], (STOPPED, LIMIT))

    def test_mode_pause_freezes_active_budget_then_resumes(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.fire_next_timer()
        self.set_mode(5)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.now += 50000
        self.set_mode(3)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        active_periods = struct.unpack('<I', self.h.read(
            self.symbols['FM_cardioPaceStatus'] + PACE_STATUS_ACTIVE, 4))[0]
        self.assertLess(active_periods, 10, 'time outside REC is excluded from the 30 s budget')
        self.assertEqual(self.status()[0], RUNNING)

    def test_teardown_stops_the_pump_and_cancels_work(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.call('x70_lifetime_teardown', 0)
        self.assertEqual(self.status()[:2], (STOPPED, TEARDOWN))

    def test_device_context_dropout_waiting_or_in_flight_is_not_sampled_as_removal(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.set_mode(5)
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.assertEqual(self.status()[0], RUNNING)
        self.h.write(self.device + 0x114, struct.pack('<i', 1))
        self.set_mode(3)
        self.call('pace_fixture_mode_changed')
        self.fire_next_timer()
        self.call('pace_fixture_active', 1)
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.h.write(self.device + 0x114, struct.pack('<i', 1))
        self.call('pace_fixture_active', 0)
        self.completed()
        self.fire_next_timer()
        self.assertEqual(self.status()[:2], (RUNNING, 0))
        self.assertEqual(self.call('FM_Cardio_mediaEpoch'), 0)

    def test_removal_sample_wakes_a_pump_waiting_outside_rec(self):
        self.set_loading([1, 0, 0])
        self.register(0)
        self.set_mode(5)
        self.fire_next_timer()
        self.assertEqual(self.status()[0], RUNNING)
        self.h.write(self.device + 0x114, struct.pack('<i', -1))
        self.assertEqual(self.call('FM_Cardio_ready'), 0)
        self.fire_next_timer()
        self.assertEqual(self.status()[:2], (STOPPED, REMOVED))


if __name__ == '__main__':
    unittest.main()
